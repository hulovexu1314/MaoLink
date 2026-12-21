#include <jni.h>
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <poll.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
#include <chrono>
#include <mutex>
#include <map>
#include <string>

namespace {
std::mutex lock;
std::map<pid_t, int> children;
std::string path(JNIEnv* env, jstring value) {
    const auto text = env->GetStringUTFChars(value, nullptr);
    if (!text)
        return {};
    std::string result(text);
    env->ReleaseStringUTFChars(value, text);
    return result;
}

int waitFor(pid_t pid, int flags) {
    int status = 0;
    int result;
    do {
        result = waitpid(pid, &status, flags);
    } while (result < 0 && errno == EINTR);
    if (!result)
        return -1;
    return result > 0 && WIFEXITED(status) ? WEXITSTATUS(status) : 255;
}

// Do not leave a proxy, controller or TUN descriptor running after the owner
// exits. A PID is never signalled after it has been reaped.
int finish(pid_t pid) {
    auto status = waitFor(pid, WNOHANG);
    if (status != -1)
        return status;
    kill(pid, SIGTERM);
    for (int i = 0; i < 40; ++i) {
        if ((status = waitFor(pid, WNOHANG)) != -1)
            return status;
        usleep(20000);
    }
    kill(pid, SIGKILL);
    return waitFor(pid, 0);
}
} // namespace

extern "C" JNIEXPORT jint JNICALL Java_io_maolink_app_Native_launch(
    JNIEnv* env, jclass, jstring image, jstring directory, jbyteArray data, jint tun, jboolean validate) {
    const auto executable = path(env, image), home = path(env, directory);
    const auto length = env->GetArrayLength(data);
    if (executable.empty() || home.empty() || length < 1 || length > 24 * 1024 * 1024)
        return -1;
    std::string config(length + 4, '\0');
    for (int i = 0; i < 4; ++i)
        config[i] = static_cast<char>((length >> (8 * i)) & 0xff);
    env->GetByteArrayRegion(data, 0, length, reinterpret_cast<jbyte*>(config.data() + 4));
    if (env->ExceptionCheck())
        return -1;
    const auto parent = getpid();
    int input[2];
    if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, input) < 0)
        return -1;
    const char* args[] = {executable.c_str(), home.c_str(), validate ? "validate" : "run", nullptr};
    const auto pid = fork();
    if (pid == 0) {
        // This is an ART process. Use only async-signal-safe operations until exec.
        if (prctl(PR_SET_PDEATHSIG, SIGKILL) != 0 || getppid() != parent)
            _exit(126);
        if (dup2(input[0], STDIN_FILENO) < 0)
            _exit(126);
        close(input[0]);
        close(input[1]);
        if (tun >= 0 && (dup2(tun, 3) < 0 || fcntl(3, F_SETFD, 0) < 0))
            _exit(126);
        const int sink = open("/dev/null", O_WRONLY | O_CLOEXEC);
        if (sink < 0 || dup2(sink, STDOUT_FILENO) < 0 || dup2(sink, STDERR_FILENO) < 0)
            _exit(126);
        // No shell, downloaded executable or configuration file. The binary
        // comes from the package's installed native library directory.
        execv(args[0], const_cast<char* const*>(args));
        _exit(127);
    }
    close(input[0]);
    size_t sent = 0;
    if (pid > 0) {
        fcntl(input[1], F_SETFL, O_NONBLOCK);
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (sent < config.size() && std::chrono::steady_clock::now() < deadline) {
            pollfd fd{input[1], POLLOUT, 0};
            const int ready = poll(&fd, 1, 250);
            if (!ready || (ready < 0 && errno == EINTR))
                continue;
            if (ready < 0 || fd.revents & (POLLERR | POLLHUP))
                break;
            auto written = send(fd.fd, config.data() + sent, config.size() - sent, MSG_NOSIGNAL);
            if (written < 0 && (errno == EAGAIN || errno == EINTR))
                continue;
            if (written <= 0)
                break;
            sent += size_t(written);
        }
    }
    if (pid < 0 || sent != config.size()) {
        close(input[1]);
        if (pid > 0)
            finish(pid);
        return -1;
    }
    std::lock_guard guard(lock);
    children.emplace(pid, input[1]);
    return pid;
}

extern "C" JNIEXPORT jint JNICALL Java_io_maolink_app_Native_concordReady(
    JNIEnv*, jclass, jint pid, jboolean vpn) {
    std::lock_guard guard(lock);
    const auto it = children.find(pid);
    if (it == children.end())
        return -1;
    unsigned char reply{};
    const auto count = recv(it->second, &reply, 1, MSG_DONTWAIT);
    if (count < 0 && (errno == EAGAIN || errno == EINTR))
        return 0;
    return count == 1 && reply == (vpn ? 0xa1 : 0xa0) ? 1 : -1;
}

extern "C" JNIEXPORT jboolean JNICALL Java_io_maolink_app_Native_switchMode(
    JNIEnv*, jclass, jint pid, jint which) {
    std::lock_guard guard(lock);
    const auto it = children.find(pid);
    if (it == children.end() || which < 0 || which > 2)
        return JNI_FALSE;
    const unsigned char value = static_cast<unsigned char>(which);
    if (send(it->second, &value, 1, MSG_NOSIGNAL) != 1)
        return JNI_FALSE;
    pollfd fd{it->second, POLLIN, 0};
    unsigned char reply = 0xff;
    return poll(&fd, 1, 2000) > 0 && recv(fd.fd, &reply, 1, MSG_DONTWAIT) == 1 && reply == value;
}

extern "C" JNIEXPORT jint JNICALL Java_io_maolink_app_Native_status(
    JNIEnv*, jclass, jint pid, jboolean stop) {
    std::lock_guard guard(lock);
    if (!children.contains(pid))
        return 255;
    int result = stop ? finish(pid) : waitFor(pid, WNOHANG);
    if (result != -1) {
        close(children.at(pid));
        children.erase(pid);
    }
    return result;
}
