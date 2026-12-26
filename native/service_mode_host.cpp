// This executable links only the static CRT and Windows libraries. It never loads Qt or a user plugin.
#include <winsock2.h>
#include <iphlpapi.h>
#include <sddl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <winhttp.h>
#include "service_mode_policy.hpp"
#include "network_guard.hpp"
#include "core_backend.hpp"
#include "concord_profile.hpp"
#include <functional>
#include <thread>

// The service uses runtimeFiles exclusively. It never exports share links.
namespace mx {
std::string base64Encode(const std::string&) {
    return {};
}
} // namespace mx

namespace {
using namespace ml::serviceMode::wire;
constexpr auto coreFile = ml::MihomoBackend::executable;
constexpr auto coreDigest = ml::MihomoBackend::digest;
constexpr auto concordFile = ml::ConcordBackend::executable;
constexpr auto concordDigest = ml::ConcordBackend::digest;
constexpr auto sitesDigest = "f29ef6fa36cf87a34a9892f87cc9b27e37d162a1afca024fdd746b8ca3277729";
constexpr auto countryDigest = "875730720c3fb8523f9a868d11a94e08041f9bc4487cb80d2d207497b76a9294";
constexpr auto product = L"MaoLink 内核服务";
using Local = std::unique_ptr<void, decltype(&LocalFree)>;

struct Security {
    Local data{nullptr, LocalFree};
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, FALSE};
    explicit Security(const wstring& sddl) {
        PSECURITY_DESCRIPTOR raw = nullptr;
        require(ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl.c_str(), SDDL_REVISION_1, &raw,
                                                                     nullptr) != FALSE);
        data.reset(raw);
        sa.lpSecurityDescriptor = raw;
    }
};

fs::path module() {
    wstring path(32768, 0);
    const auto n = GetModuleFileNameW(nullptr, path.data(), DWORD(path.size()));
    require(n && n < path.size());
    path.resize(n);
    return path;
}
wstring userSid(HANDLE process) {
    HANDLE token = nullptr;
    require(OpenProcessToken(process, TOKEN_QUERY, &token) != FALSE);
    Handle held(token);
    DWORD bytes = 0;
    GetTokenInformation(token, TokenUser, nullptr, 0, &bytes);
    require(bytes && bytes <= 65536);
    std::vector<BYTE> buf(bytes);
    require(GetTokenInformation(token, TokenUser, buf.data(), bytes, &bytes) != FALSE);
    LPWSTR raw = nullptr;
    require(ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(buf.data())->User.Sid, &raw) != FALSE);
    Local mem(raw, LocalFree);
    return raw;
}
struct Client {
    DWORD id;
    Handle process;
    wstring sid;
    fs::path image;
    explicit Client(DWORD pid)
        : id(pid), process(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, pid)) {
        require(process && WaitForSingleObject(process.get(), 0) == WAIT_TIMEOUT);
        wstring buf(32768, 0);
        DWORD count = DWORD(buf.size());
        require(QueryFullProcessImageNameW(process.get(), 0, buf.data(), &count) != FALSE);
        buf.resize(count);
        image = buf;
        require(_wcsicmp(image.filename().c_str(), ml::images::desktop) == 0 &&
                GetDriveTypeW(image.root_path().c_str()) == DRIVE_FIXED);
        sid = userSid(process.get());
    }
};
bool plainDirectory(const fs::path& folder) {
    const auto attrs = GetFileAttributesW(folder.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES) {
        const auto error = GetLastError();
        require(error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND);
        return false;
    }
    require((attrs & FILE_ATTRIBUTE_DIRECTORY) && !(attrs & FILE_ATTRIBUTE_REPARSE_POINT));
    return true;
}
void removeFiles(const fs::path& folder, ServiceImage image = ServiceImage::Current) {
    if (!plainDirectory(folder))
        return;
    const bool legacy = image == ServiceImage::Legacy;
    for (auto file : {legacy ? legacyHostFile : hostFile,
                      legacy ? L"mihomo-windows-amd64-compatible-v1.19.35.exe" : coreFile,
                      legacy ? L"concord-v0.1.1.3-x86_64-pc-windows-msvc.exe" : concordFile,
                      L"Country.mmdb", L"geosite.dat", L"cache.db"}) {
        const auto path = folder / file;
        const auto attrs = GetFileAttributesW(path.c_str());
        if (attrs == INVALID_FILE_ATTRIBUTES) {
            require(GetLastError() == ERROR_FILE_NOT_FOUND);
            continue;
        }
        if (!(attrs & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)))
            DeleteFileW(path.c_str());
    }
    // Never recurse. A locked file or an unknown entry keeps the retired directory intact.
    require(RemoveDirectoryW(folder.c_str()) != FALSE);
}
void moveServiceDirectory(const fs::path& from, const fs::path& to) {
    const auto installed = directory();
    require(from.is_absolute() && to.is_absolute() && from.parent_path() == installed.parent_path() &&
            to.parent_path() == installed.parent_path() && (from == installed || to == installed));
    const auto old = (from == installed ? to : from).filename().wstring();
    constexpr std::wstring_view prefix = L"MaoLink Service.old-";
    require(old.starts_with(prefix) && digestText(ascii(std::wstring_view(old).substr(prefix.size()))));
    for (int i = 0;; ++i) {
        require(plainDirectory(from));
        // Same parent, no copying across volumes and no replacement of an existing directory.
        if (MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_WRITE_THROUGH))
            return;
        const auto error = GetLastError();
        require(i < 25 && (error == ERROR_SHARING_VIOLATION || error == ERROR_ACCESS_DENIED));
        Sleep(100);
    }
}
SERVICE_STATUS_PROCESS awaitStable(SC_HANDLE svc) {
    const auto until = GetTickCount64() + 18000;
    for (;;) {
        const auto current = status(svc);
        if (current.dwCurrentState == SERVICE_STOPPED || current.dwCurrentState == SERVICE_RUNNING)
            return current;
        require(GetTickCount64() < until && (current.dwCurrentState == SERVICE_START_PENDING ||
                                             current.dwCurrentState == SERVICE_STOP_PENDING));
        Sleep(120);
    }
}
void start(SC_HANDLE svc) {
    if (awaitStable(svc).dwCurrentState == SERVICE_RUNNING)
        return;
    if (!StartServiceW(svc, 0, nullptr))
        require(GetLastError() == ERROR_SERVICE_ALREADY_RUNNING);
    require(awaitStable(svc).dwCurrentState == SERVICE_RUNNING);
}
void stop(SC_HANDLE svc) {
    const auto current = awaitStable(svc);
    if (current.dwCurrentState == SERVICE_STOPPED)
        return;
    Handle exited(OpenProcess(SYNCHRONIZE, FALSE, current.dwProcessId));
    SERVICE_STATUS pending{};
    if (!ControlService(svc, SERVICE_CONTROL_STOP, &pending))
        require(GetLastError() == ERROR_SERVICE_NOT_ACTIVE);
    require(awaitStable(svc).dwCurrentState == SERVICE_STOPPED);
    if (exited)
        WaitForSingleObject(exited.get(), 2000);
}
int uninstall(Service& svc) {
    const auto image = installedImage(svc.get());
    require(image != ServiceImage::Unknown && status(svc.get()).dwCurrentState == SERVICE_STOPPED);
    const auto folder = directory();
    const auto token = nonce();
    const auto retired = folder.parent_path() / (L"MaoLink Service.old-" + wstring(token.begin(), token.end()));
    const bool present = plainDirectory(folder);
    if (present)
        moveServiceDirectory(folder, retired);
    // Keep the original SCM entry and its files together if deregistration fails.
    if (!DeleteService(svc.get())) {
        if (present)
            moveServiceDirectory(retired, folder);
        return 1;
    }
    svc.reset();
    if (present) {
        for (int i = 0;; ++i) {
            try {
                removeFiles(retired, image);
                break;
            } catch (...) {
                if (i == 20)
                    return ERROR_DIR_NOT_EMPTY;
                Sleep(100);
            }
        }
    }
    return 0;
}
void install(SC_HANDLE manager, DWORD pid) {
    const auto host = module(), package = host.parent_path(), folder = directory();
    Client caller(pid);
    const Verified gui(caller.image);
#ifdef MAOLINK_STANDALONE
    // Derive the only valid component directory from the *calling process*,
    // not the elevated user's profile, arguments, or working directory.
    HANDLE raw = nullptr;
    require(OpenProcessToken(caller.process.get(), TOKEN_QUERY | TOKEN_IMPERSONATE, &raw) != FALSE);
    Handle token(raw);
    PWSTR data = nullptr;
    require(SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, token.get(), &data)));
    std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> owner(data, CoTaskMemFree);
    const auto expected = fs::path(data) / L"MaoLink" / L"bundles" / gui.digest / hostFile;
    require(_wcsicmp(host.c_str(), expected.c_str()) == 0);
#else
    require(_wcsicmp(caller.image.c_str(), (package / ml::images::desktop).c_str()) == 0);
#endif
    const auto command = servicePrefix() + caller.sid + L" " + wstring(gui.digest.begin(), gui.digest.end());
    Security directoryAcl(L"O:BAG:BAD:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)");
    // A pre-existing directory, including a junction, is never reused or recursively removed.
    require(CreateDirectoryW(folder.c_str(), &directoryAcl.sa) != FALSE);
    auto svc = service(nullptr);
    try {
        Verified(host).copyTo(folder / hostFile);
        Verified(package / L"core" / coreFile, coreDigest).copyTo(folder / coreFile);
        Verified(package / L"core" / concordFile, concordDigest).copyTo(folder / concordFile);
        Verified(package / L"core" / L"Country.mmdb", countryDigest).copyTo(folder / L"Country.mmdb");
        Verified(package / L"core" / L"geosite.dat", sitesDigest).copyTo(folder / L"geosite.dat");
        svc = service(CreateServiceW(manager, serviceName, product,
                                     SERVICE_CHANGE_CONFIG | SERVICE_QUERY_CONFIG | SERVICE_QUERY_STATUS |
                                         SERVICE_START | SERVICE_STOP | DELETE,
                                     SERVICE_WIN32_OWN_PROCESS, SERVICE_AUTO_START, SERVICE_ERROR_NORMAL,
                                     command.c_str(), nullptr, nullptr, nullptr, L"LocalSystem", nullptr));
        require(bool(svc));
        // TUN needs driver loading. Do not inherit the service account's full privilege set.
        wchar_t needed[] = SE_CHANGE_NOTIFY_NAME L"\0" SE_LOAD_DRIVER_NAME L"\0";
        SERVICE_REQUIRED_PRIVILEGES_INFOW reduced{needed};
        require(ChangeServiceConfig2W(svc.get(), SERVICE_CONFIG_REQUIRED_PRIVILEGES_INFO, &reduced) != FALSE);
        start(svc.get());
    } catch (...) {
        if (svc) {
            stop(svc.get());
            (void)uninstall(svc);
        } else {
            removeFiles(folder);
        }
        throw;
    }
}
int manage(const wstring& action, DWORD pid) {
    const bool create = action == L"--install";
    auto manager =
        service(OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT | (create ? SC_MANAGER_CREATE_SERVICE : 0)));
    require(bool(manager));
    if (create) {
        install(manager.get(), pid);
        return 0;
    }
    const bool erase = action == L"--uninstall";
    const auto permissions = SERVICE_QUERY_CONFIG | SERVICE_QUERY_STATUS |
                             (action == L"--start" ? SERVICE_START : SERVICE_STOP) | (erase ? DELETE : 0);
    auto svc = service(OpenServiceW(manager.get(), serviceName, permissions));
    const auto image = svc ? installedImage(svc.get()) : ServiceImage::Unknown;
    require(image == ServiceImage::Current || (erase && image == ServiceImage::Legacy));
    if (action == L"--start")
        start(svc.get());
    else {
        stop(svc.get());
        if (erase) {
            ml::networkGuard::release();
            return uninstall(svc);
        }
    }
    return 0;
}

Handle serverPipe(const wstring& name, Security& access, bool first, DWORD count) {
    Handle pipe(CreateNamedPipeW(
        name.c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | (first ? FILE_FLAG_FIRST_PIPE_INSTANCE : 0),
        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, count, 65536, 65536, 1000,
        &access.sa));
    require(pipe.get() != INVALID_HANDLE_VALUE);
    return pipe;
}
bool connectPipe(HANDLE pipe, HANDLE stopEvent) {
    Operation op;
    const BOOL connected = ConnectNamedPipe(pipe, &op.ov);
    if (!connected && GetLastError() == ERROR_PIPE_CONNECTED)
        return true;
    if (!connected && GetLastError() == ERROR_NO_DATA)
        return false;
    op.complete(pipe, connected, INFINITE, stopEvent);
    return true;
}
DWORD peer(HANDLE pipe) {
    ULONG pid = 0;
    require(GetNamedPipeClientProcessId(pipe, &pid) && pid);
    return pid;
}

bool controllerOwned(DWORD pid, unsigned short port);

// The job has exactly one process and the service is the only holder of its kill-on-close handle.
class Core {
    Handle job, process;

  public:
    HANDLE child() const { return process.get(); }
    DWORD id() const { return GetProcessId(child()); }
    ~Core() { terminate(); }
    void terminate() noexcept {
        if (job) {
            job.reset();
            if (process)
                WaitForSingleObject(child(), 3000);
        }
    }
    void launch(const string& runtime, bool concord, unsigned short controller) {
        const auto root = directory(), path = root / (concord ? concordFile : coreFile);
        const Verified image(path, concord ? concordDigest : coreDigest);
        ml::ConcordProfile profile;
        if (concord)
            profile.create(root, runtime);
        job.reset(CreateJobObjectW(nullptr, nullptr));
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags =
            JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_ACTIVE_PROCESS;
        limits.BasicLimitInformation.ActiveProcessLimit = 1;
        require(job &&
                SetInformationJobObject(job.get(), JobObjectExtendedLimitInformation, &limits, sizeof limits));
        HANDLE reader = nullptr, writer = nullptr;
        SECURITY_ATTRIBUTES inheritable{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
        require(CreatePipe(&reader, &writer, &inheritable, 0) != FALSE);
        Handle input(reader), output(writer);
        Handle sink(CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &inheritable,
                                OPEN_EXISTING, 0, nullptr));
        require(sink.get() != INVALID_HANDLE_VALUE && SetHandleInformation(writer, HANDLE_FLAG_INHERIT, 0));
        SIZE_T length = 0;
        InitializeProcThreadAttributeList(nullptr, 2, 0, &length);
        std::vector<BYTE> bytes(length);
        auto list = reinterpret_cast<PPROC_THREAD_ATTRIBUTE_LIST>(bytes.data());
        require(InitializeProcThreadAttributeList(list, 2, 0, &length) != FALSE);
        std::unique_ptr<std::remove_pointer_t<PPROC_THREAD_ATTRIBUTE_LIST>,
                        decltype(&DeleteProcThreadAttributeList)>
            cleanup(list, DeleteProcThreadAttributeList);
        HANDLE inherited[] = {reader, sink.get()}, jobHandle = job.get();
        require(UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherited, sizeof inherited,
                                          nullptr, nullptr) &&
                UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_JOB_LIST, &jobHandle, sizeof jobHandle,
                                          nullptr, nullptr));
        STARTUPINFOEXW si{};
        si.StartupInfo.cb = sizeof si;
        si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
        si.StartupInfo.hStdInput = reader;
        si.StartupInfo.hStdOutput = si.StartupInfo.hStdError = sink.get();
        si.lpAttributeList = list;
        PROCESS_INFORMATION info{};
        const auto args = concord ? ml::ConcordBackend::arguments(false) : ml::MihomoBackend::arguments(false);
        wstring cmd = L"\"" + path.wstring() + L"\"" + args;
        require(CreateProcessW(path.c_str(), cmd.data(), nullptr, nullptr, TRUE,
                               CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT, nullptr, root.c_str(),
                               &si.StartupInfo, &info) != FALSE);
        process.reset(info.hProcess);
        CloseHandle(info.hThread);
        input.reset();
        if (concord) {
            output.reset();
            // Do not retain the privileged controller secret in a temporary file
            // past startup. Never assume an unrelated listener belongs to us.
            const auto until = GetTickCount64() + 10000;
            while (!controllerOwned(id(), controller))
                require(GetTickCount64() < until && WaitForSingleObject(child(), 60) == WAIT_TIMEOUT);
            return;
        }
        bool sent = false;
        std::thread write([&] {
            DWORD count = 0;
            sent = WriteFile(writer, runtime.data(), DWORD(runtime.size()), &count, nullptr) &&
                   count == runtime.size();
        });
        if (WaitForSingleObject(write.native_handle(), 10000) != WAIT_OBJECT_0) {
            CancelSynchronousIo(write.native_handle());
            terminate();
        }
        write.join();
        require(sent && job);
    }
};

bool controllerOwned(DWORD pid, unsigned short port) {
    DWORD len = 0;
    GetExtendedTcpTable(nullptr, &len, FALSE, AF_INET, TCP_TABLE_OWNER_PID_LISTENER, 0);
    if (!len)
        return false;
    std::vector<BYTE> buffer(len);
    if (GetExtendedTcpTable(buffer.data(), &len, FALSE, AF_INET, TCP_TABLE_OWNER_PID_LISTENER, 0))
        return false;
    const auto table = reinterpret_cast<PMIB_TCPTABLE_OWNER_PID>(buffer.data());
    for (DWORD i = 0; i < table->dwNumEntries; ++i) {
        const auto& row = table->table[i];
        if (row.dwOwningPid == pid && ntohs(static_cast<unsigned short>(row.dwLocalPort)) == port &&
            row.dwLocalAddr == htonl(INADDR_LOOPBACK))
            return true;
    }
    return false;
}
struct CloseHttp {
    void operator()(HINTERNET h) const { WinHttpCloseHandle(h); }
};
using Http = std::unique_ptr<void, CloseHttp>;
struct Broker {
    Policy policy;
    std::unique_ptr<ml::networkGuard::Lease> protection;
    bool createdBlock = false;
    Core core;
    string secret = nonce();
    Http http{WinHttpOpen(L"MaoLinkService", WINHTTP_ACCESS_TYPE_NO_PROXY, nullptr, nullptr, 0)};

    void launch(Json config) {
        require(bool(http));
        const bool guarded = config.value("maolink-guard", false);
        config.erase("maolink-guard");
        const bool concord = config.value("maolink-concord", false);
        config.erase("maolink-concord");
        policy.validate(config);
        if (guarded) {
            require(config.at("mode") == "global" && config.at("rules") == Json::array({"MATCH,GLOBAL"}));
            bool hasGlobal = false;
            for (const auto& group : config.at("proxy-groups")) {
                hasGlobal |= group.at("name") == "GLOBAL";
                for (const auto& member : group.at("proxies"))
                    require(member != "DIRECT" && member != "COMPATIBLE" && member != "PASS" && member != "PASS-RULE");
            }
            require(hasGlobal);
            // Only this exclusive session can change the guard until teardown.
            createdBlock = !ml::networkGuard::active();
            protection = std::make_unique<ml::networkGuard::Lease>(directory() / (concord ? concordFile : coreFile));
        }
        config["secret"] = secret; // The caller never gets the privileged control token.
        core.launch(config.dump(), concord, policy.controller);
    }
    string request(const Json& cmd) const {
        keys(cmd, {"method", "path", "body"});
        const auto& method = cmd.at("method").get_ref<const string&>();
        const auto& path = cmd.at("path").get_ref<const string&>();
        const auto& body = cmd.at("body");
        if (path == "/maolink/guard-tun") {
            require(protection && policy.tun && method == "POST" && body.is_null() &&
                    WaitForSingleObject(core.child(), 0) == WAIT_TIMEOUT);
            protection->permitTunnel();
            return "{}";
        }
        if (protection && path == "/configs" && method == "PATCH" && body.contains("mode"))
            require(body.at("mode") == "global");
        require(policy.accepts(method, path, body) && WaitForSingleObject(core.child(), 0) == WAIT_TIMEOUT &&
                controllerOwned(core.id(), policy.controller));
        Http conn(WinHttpConnect(http.get(), L"127.0.0.1", policy.controller, 0));
        require(bool(conn));
        Http req(WinHttpOpenRequest(conn.get(), wstring(method.begin(), method.end()).c_str(),
                                    wstring(path.begin(), path.end()).c_str(), nullptr, WINHTTP_NO_REFERER,
                                    WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_ESCAPE_DISABLE));
        DWORD disable = WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
        const int timeout = path.find("/delay?") != string::npos ? 7500 : method == "PATCH" ? 6000 : 3000;
        require(req && WinHttpSetOption(req.get(), WINHTTP_OPTION_DISABLE_FEATURE, &disable, sizeof disable) &&
                WinHttpSetTimeouts(req.get(), 1000, 1000, timeout, timeout));
        const auto auth = L"Authorization: Bearer " + wstring(secret.begin(), secret.end()) +
                          L"\r\nContent-Type: application/json\r\n";
        auto data = body.is_null() ? string{} : body.dump();
        const DWORD n = DWORD(data.size());
        require(WinHttpSendRequest(req.get(), auth.c_str(), DWORD(-1), n ? data.data() : nullptr, n, n, 0) &&
                WinHttpReceiveResponse(req.get(), nullptr));
        DWORD code = 0, bytes = sizeof code;
        require(WinHttpQueryHeaders(req.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr,
                                    &code, &bytes, nullptr) &&
                code >= 200 && code < 300);
        string result;
        for (;;) {
            char buf[16384]{};
            DWORD received = 0;
            require(WinHttpReadData(req.get(), buf, sizeof buf, &received) != FALSE);
            if (!received)
                break;
            require(result.size() + received <= maxBytes);
            result.append(buf, received);
        }
        if (path == "/configs" && method == "GET") {
            const auto cfg = parse(result);
            return Json{{"allow-lan", cfg.at("allow-lan")},
                        {"bind-address", cfg.at("bind-address")},
                        {"mixed-port", cfg.at("mixed-port")},
                        {"mode", cfg.at("mode")},
                        {"tun", {{"enable", cfg.at("tun").at("enable")}}}}
                .dump();
        }
        return result.empty() ? "{}" : result;
    }
};

Handle stopped;
SERVICE_STATUS_HANDLE serviceStatus{};
wstring ownerSid;
string clientDigest;

void serveApi(HANDLE pipe, HANDLE quit, const Client& client, const Broker& broker) {
    while (WaitForSingleObject(quit, 0) == WAIT_TIMEOUT) {
        try {
            require(connectPipe(pipe, quit) && peer(pipe) == client.id &&
                    WaitForSingleObject(client.process.get(), 0) == WAIT_TIMEOUT);
            const auto input = receive(pipe, 4000, 16384, quit);
            const auto result = broker.request(parse(input));
            send(pipe, result, 6000, quit);
            // Bounded acknowledgement prevents DisconnectNamedPipe discarding an unread reply.
            receive(pipe, 1000, 8, quit);
        } catch (...) {
            // A closed pipe is an error result, never forward raw diagnostics or credentials.
        }
        DisconnectNamedPipe(pipe);
    }
}

void runSession(HANDLE lease, Security& access) {
    Client client(peer(lease));
    require(client.sid == ownerSid && Verified(client.image, clientDigest).digest == clientDigest);
    auto config = parse(receive(lease, 10000, maxBytes, stopped.get()));
    if (config.contains("guard-control")) {
        require(config.size() == 1);
        if (config.at("guard-control") == "release")
            ml::networkGuard::release();
        else if (config.at("guard-control") == "arm")
            ml::networkGuard::installBlock();
        else
            require(config.at("guard-control") == "status");
        send(lease, Json{{"active", ml::networkGuard::active()}}.dump(), 3000, stopped.get());
        receive(lease, 1000, 8, stopped.get());
        return;
    }
    Broker broker;
    broker.launch(std::move(config));
    const auto token = nonce();
    const auto name = pipeName + wstring(L".") + wstring(token.begin(), token.end());
    Handle quit(CreateEventW(nullptr, TRUE, FALSE, nullptr));
    require(bool(quit));
    // Dedicated, bounded endpoints let a batch of five probes run alongside stats and TUN control.
    constexpr DWORD capacity = 8;
    std::array<Handle, capacity> pipes;
    std::array<std::jthread, capacity> threads;
    struct EndSession {
        HANDLE signal;
        Core& core;
        ~EndSession() {
            SetEvent(signal);
            core.terminate();
        }
    } guard{quit.get(), broker.core};
    for (DWORD i = 0; i < capacity; ++i) {
        pipes[i] = serverPipe(name, access, !i, capacity);
        threads[i] = std::jthread(serveApi, pipes[i].get(), quit.get(), std::cref(client), std::cref(broker));
    }
    send(lease, Json{{"pid", broker.core.id()}, {"channel", token}}.dump(), 3000, stopped.get());
    // A pending read wakes on a stop request or broken pipe, with no idle polling.
    DWORD length = 0, bytes = 0;
    Operation read;
    if (!ReadFile(lease, &length, sizeof length, nullptr, &read.ov)) {
        require(GetLastError() == ERROR_IO_PENDING);
        HANDLE signals[] = {read.event.get(), stopped.get(), broker.core.child(), client.process.get()};
        if (WaitForMultipleObjects(4, signals, FALSE, INFINITE) != WAIT_OBJECT_0) {
            CancelIoEx(lease, &read.ov);
            GetOverlappedResult(lease, &read.ov, &bytes, TRUE);
            return;
        }
    }
    require(GetOverlappedResult(lease, &read.ov, &bytes, FALSE) && bytes == sizeof length && length == 4);
    char command[4]{};
    transfer(lease, false, command, sizeof command, GetTickCount64() + 1000, stopped.get());
    const std::string_view action(command, sizeof command);
    require(action == "stop" || action == "undo");
    SetEvent(quit.get());
    broker.core.terminate();
    // An explicit cancellation of a refused automatic proxy takeover can
    // undo only this lease's own block. A broken pipe always leaves it intact.
    if (action == "undo" && broker.createdBlock && broker.protection && !broker.policy.tun &&
        WaitForSingleObject(broker.core.child(), 0) == WAIT_OBJECT_0) {
        for (auto& thread : threads)
            thread.join();
        require(WaitForSingleObject(stopped.get(), 0) == WAIT_TIMEOUT &&
                WaitForSingleObject(client.process.get(), 0) == WAIT_TIMEOUT);
        broker.protection.reset();
        ml::networkGuard::release();
    }
    send(lease, "stopped", 1000);
    receive(lease, 1000, 8);
}

void report(DWORD state, DWORD error = NO_ERROR) {
    SERVICE_STATUS info{};
    info.dwServiceType = SERVICE_WIN32_OWN_PROCESS;
    info.dwCurrentState = state;
    info.dwControlsAccepted = state == SERVICE_RUNNING ? SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_SHUTDOWN : 0;
    info.dwWin32ExitCode = error;
    if (state == SERVICE_START_PENDING || state == SERVICE_STOP_PENDING) {
        info.dwWaitHint = 20000;
        info.dwCheckPoint = 1;
    }
    SetServiceStatus(serviceStatus, &info);
}
void WINAPI control(DWORD command) {
    if (command == SERVICE_CONTROL_STOP || command == SERVICE_CONTROL_SHUTDOWN) {
        report(SERVICE_STOP_PENDING);
        SetEvent(stopped.get());
    }
}
void WINAPI serviceMain(DWORD, LPWSTR*) {
    serviceStatus = RegisterServiceCtrlHandlerW(serviceName, control);
    if (!serviceStatus)
        return;
    report(SERVICE_START_PENDING);
    try {
        stopped.reset(CreateEventW(nullptr, TRUE, FALSE, nullptr));
        require(stopped && userSid(GetCurrentProcess()) == L"S-1-5-18" &&
                _wcsicmp(module().c_str(), (directory() / hostFile).c_str()) == 0);
        // FILE_READ_DATA | FILE_WRITE_DATA | SYNCHRONIZE only. No FILE_CREATE_PIPE_INSTANCE for the owner.
        Security access(L"D:P(A;;GA;;;SY)(A;;0x00100003;;;" + ownerSid + L")");
        auto pipe = serverPipe(pipeName, access, true, 1);
        report(SERVICE_RUNNING);
        while (WaitForSingleObject(stopped.get(), 0) == WAIT_TIMEOUT) {
            try {
                if (connectPipe(pipe.get(), stopped.get()))
                    runSession(pipe.get(), access);
            } catch (...) {
                // Discard the current lease. The next connection must authenticate afresh.
            }
            DisconnectNamedPipe(pipe.get());
        }
    } catch (...) {
        report(SERVICE_STOPPED, ERROR_SERVICE_SPECIFIC_ERROR);
        return;
    }
    report(SERVICE_STOPPED);
}
} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, LPWSTR, int) {
    int argc = 0;
    auto args = CommandLineToArgvW(GetCommandLineW(), &argc);
    Local mem(args, LocalFree);
    try {
        require(args && argc >= 2);
        const wstring action = args[1];
        if (action == L"--service" && argc == 4) {
            ownerSid = args[2];
            PSID value = nullptr;
            require(ConvertStringSidToSidW(ownerSid.c_str(), &value) != FALSE);
            Local sid(value, LocalFree);
            LPWSTR normalized = nullptr;
            require(ConvertSidToStringSidW(value, &normalized) != FALSE);
            Local normalizedSid(normalized, LocalFree);
            clientDigest = ascii(args[3]);
            require(ownerSid == normalized && digestText(clientDigest));
            SERVICE_TABLE_ENTRYW table[] = {{const_cast<LPWSTR>(serviceName), serviceMain}, {nullptr, nullptr}};
            return StartServiceCtrlDispatcherW(table) ? 0 : 1;
        }
        const bool installing = action == L"--install" && argc == 3;
        require(installing ||
                (argc == 2 && (action == L"--start" || action == L"--stop" || action == L"--uninstall")));
        DWORD pid = 0;
        if (installing) {
            const wstring id = args[2];
            require(id.size() <= 10 && id.find_first_not_of(L"0123456789") == wstring::npos);
            pid = std::stoul(id);
            require(pid != 0);
        }
        return manage(action, pid);
    } catch (...) {
        return 1;
    }
}
