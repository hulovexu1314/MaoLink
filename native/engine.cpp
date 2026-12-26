#include "engine.hpp"
#include "package.hpp"
#include "service_mode.hpp"
#include "node_dns.hpp"
#include "policy.hpp"
#include "routing.hpp"
#include "groups.hpp"
#include "loopback_port.hpp"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <bcrypt.h>
#include "concord_profile.hpp"
#include <iphlpapi.h>
#include <shlobj.h>
#include <winhttp.h>

#include "export.hpp"

#include <algorithm>
#include <array>
#include <filesystem>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <type_traits>
#include <unordered_set>

namespace ml {
namespace {
using Json = nlohmann::json;
using std::string;
using std::wstring;
namespace fs = std::filesystem;

constexpr size_t maxConfig = 12 * 1024 * 1024;

struct Close {
    void operator()(HANDLE h) const {
        if (h != INVALID_HANDLE_VALUE)
            CloseHandle(h);
    }
};
struct CloseHttp {
    void operator()(HINTERNET h) const { WinHttpCloseHandle(h); }
};
using Handle = std::unique_ptr<void, Close>;
using Http = std::unique_ptr<void, CloseHttp>;

void require(bool condition, const char* msg) {
    if (!condition)
        throw std::runtime_error(msg);
}

string hex(const BYTE* data, size_t size) {
    constexpr char digits[] = "0123456789abcdef";
    string result;
    result.reserve(2 * size);
    for (size_t i = 0; i < size; ++i) {
        result += digits[data[i] >> 4];
        result += digits[data[i] & 15];
    }
    return result;
}

string randomId() {
    BYTE bytes[32]{};
    require(BCryptGenRandom(nullptr, bytes, sizeof bytes, BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0,
            "系统随机数生成失败");
    return hex(bytes, sizeof bytes);
}

// Deny writes and deletion until CreateProcess has mapped the verified image.
struct VerifiedCore {
    fs::path path, resources;
    Handle image;
    const bool concord, trustedForService;

    explicit VerifiedCore(const CoreImage& build)
        : concord(build.isConcord()), trustedForService(build.bundled()) {
        require(!concord || build.bundled(), "Concord 只允许使用内置版本");
        const auto root = ml::package::root();
        require(!root.isEmpty(), "无法获取 MaoLink 组件路径");
        resources = fs::path(root.toStdWString()) / L"core";
        const auto binary = concord ? ConcordBackend::executable : MihomoBackend::executable;
        path = build.bundled() ? resources / binary : fs::path(build.file.toStdWString());
        require(path.filename() == binary, "代理内核文件名无效，请恢复内置版本或重新更新");
        const string expected = concord        ? ConcordBackend::digest
                                : build.bundled() ? MihomoBackend::digest
                                                  : build.digest.toStdString();
        image.reset(CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_SEQUENTIAL_SCAN, nullptr));
        BY_HANDLE_FILE_INFORMATION info{};
        require(image.get() != INVALID_HANDLE_VALUE && GetFileInformationByHandle(image.get(), &info) &&
                    !(info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)),
                "代理内核文件缺失或无法读取，请解压完整安装包");

        BCRYPT_HASH_HANDLE raw = nullptr;
        constexpr auto error = "代理内核校验失败，请重新解压安装包";
        require(BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE, &raw, nullptr, 0, nullptr, 0, 0) == 0, error);
        std::unique_ptr<void, decltype(&BCryptDestroyHash)> hash(raw, BCryptDestroyHash);
        std::array<BYTE, 65536> chunk{};
        for (;;) {
            DWORD bytes = 0;
            require(ReadFile(image.get(), chunk.data(), static_cast<DWORD>(chunk.size()), &bytes, nullptr) != 0,
                    error);
            if (!bytes)
                break;
            require(BCryptHashData(raw, chunk.data(), bytes, 0) == 0, error);
        }
        BYTE digest[32]{};
        require(BCryptFinishHash(raw, digest, sizeof digest, 0) == 0 && hex(digest, sizeof digest) == expected,
                error);
    }
};

// Never forward overrides for config, external controllers, scripts or proxy environment variables.
wstring environment() {
    wstring result;
    for (const auto* key :
         {L"APPDATA", L"HOMEDRIVE", L"HOMEPATH", L"LOCALAPPDATA", L"NUMBER_OF_PROCESSORS",
          L"PROCESSOR_ARCHITECTURE", L"PROGRAMDATA", L"SystemRoot", L"TEMP", L"TMP", L"USERPROFILE", L"windir"}) {
        auto n = GetEnvironmentVariableW(key, nullptr, 0);
        if (!n)
            continue;
        wstring value(n, 0);
        if (GetEnvironmentVariableW(key, value.data(), n) == n - 1)
            result.append(key).append(L"=").append(value); // value includes a trailing NUL
    }
    return result;
}

enum class LaunchMode { Validate, User, Service, ProtectedService };

class Process {
    fs::path dir;
    Handle job, child;

  public:
    std::unique_ptr<serviceMode::Lease> remote;
    ConcordProfile profile;
    ~Process() {
        terminate();
        profile.close();
        if (!dir.empty()) {
            std::error_code ignored;
            fs::remove(dir / L"cache.db", ignored);
            fs::remove(dir / L"Country.mmdb", ignored);
            fs::remove(dir / L"geosite.dat", ignored);
            fs::remove(dir, ignored);
        }
    }
    bool alive() const noexcept {
        return remote ? remote->alive() : (child && WaitForSingleObject(child.get(), 0) == WAIT_TIMEOUT);
    }
    DWORD pid() const { return remote ? remote->pid() : GetProcessId(child.get()); }
    void terminate() noexcept {
        if (remote) {
            remote->stop();
            return;
        }
        if (alive()) {
            TerminateJobObject(job.get(), 1);
            WaitForSingleObject(child.get(), 3000);
        }
    }
    void launch(const VerifiedCore& core, const wstring& testHome, const string& config, LaunchMode mode,
                Geography geo = {}, const Json* routed = nullptr) {
        // Validation always runs with the caller's token. A guarded start can only
        // request a service lease, even if the mode changes during validation.
        const bool checkOnly = mode == LaunchMode::Validate;
        if (mode == LaunchMode::Service || mode == LaunchMode::ProtectedService) {
            require(testHome.empty() && core.trustedForService, "服务模式仅支持随包内置的内核");
            remote = serviceMode::launch(config, mode == LaunchMode::ProtectedService, core.concord);
            return;
        }
        PWSTR local = nullptr;
        require(SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_CREATE, nullptr, &local)),
                "无法获取本机数据目录");
        std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> owner(local, CoTaskMemFree);
        auto work = (testHome.empty() ? fs::path(local) / L"MaoLink" / L"Core" : fs::path(testHome)) / randomId();
        std::error_code ec;
        require(fs::create_directories(work, ec), "无法创建内核运行目录");
        dir = work;
        auto copyData = [&](const wchar_t* filename) {
            auto path = core.resources / filename;
            auto attrs = GetFileAttributesW(path.c_str());
            require(attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_REPARSE_POINT) &&
                        fs::copy_file(path, dir / filename, ec),
                    "订阅分流加载失败，缺少规则所需的本地地理数据库");
        };
        if (geo.country)
            copyData(L"Country.mmdb");
        if (geo.sites)
            copyData(L"geosite.dat");

        // A job is assigned at process creation so a client crash cannot orphan a running core.
        job.reset(CreateJobObjectW(nullptr, nullptr));
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        require(job &&
                    SetInformationJobObject(job.get(), JobObjectExtendedLimitInformation, &limits, sizeof limits),
                "无法创建内核进程组");

        constexpr auto ioError = "无法建立内核私有输入管道";
        SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
        HANDLE read = nullptr, write = nullptr;
        require(CreatePipe(&read, &write, &sa, 0) != 0, ioError);
        Handle input(read), output(write);
        Handle sink(CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0,
                                nullptr));
        require(sink.get() != INVALID_HANDLE_VALUE && SetHandleInformation(write, HANDLE_FLAG_INHERIT, 0),
                ioError);
        Handle report;
        if (checkOnly && (routed || core.concord)) {
            HANDLE reader = nullptr, writer = nullptr;
            require(CreatePipe(&reader, &writer, &sa, 0) != 0, ioError);
            report.reset(reader);
            sink.reset(writer);
            require(SetHandleInformation(reader, HANDLE_FLAG_INHERIT, 0) != 0, ioError);
        }

        SIZE_T size = 0;
        InitializeProcThreadAttributeList(nullptr, 2, 0, &size);
        std::vector<BYTE> storage(size);
        auto list = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
        require(InitializeProcThreadAttributeList(list, 2, 0, &size) != 0, ioError);
        std::unique_ptr<std::remove_pointer_t<LPPROC_THREAD_ATTRIBUTE_LIST>,
                        decltype(&DeleteProcThreadAttributeList)>
            cleanup(list, DeleteProcThreadAttributeList);
        HANDLE inherited[] = {read, sink.get()}, jobHandle = job.get();
        require(UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherited, sizeof inherited,
                                          nullptr, nullptr) &&
                    UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_JOB_LIST, &jobHandle,
                                              sizeof jobHandle, nullptr, nullptr),
                ioError);

        STARTUPINFOEXW si{};
        si.StartupInfo.cb = sizeof si;
        si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
        si.StartupInfo.hStdInput = read;
        si.StartupInfo.hStdOutput = si.StartupInfo.hStdError = sink.get();
        si.lpAttributeList = list;
        PROCESS_INFORMATION process{};
        if (core.concord)
            profile.create(dir, config);
        const auto args = core.concord ? ConcordBackend::arguments(checkOnly) : MihomoBackend::arguments(checkOnly);
        wstring cmd = L"\"" + core.path.wstring() + L"\"" + args;
        auto env = environment();
        require(CreateProcessW(core.path.c_str(), cmd.data(), nullptr, nullptr, TRUE,
                               CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT | CREATE_UNICODE_ENVIRONMENT,
                               env.data(), dir.c_str(), &si.StartupInfo, &process) != 0,
                "无法启动代理内核");
        child.reset(process.hProcess);
        CloseHandle(process.hThread);
        input.reset();
        sink.reset();

        if (core.concord)
            output.reset();
        else {
            // Mihomo consumes the profile through stdin.
            bool sent = false;
            std::thread writer([&] {
                DWORD n = 0;
                sent = WriteFile(write, config.data(), static_cast<DWORD>(config.size()), &n, nullptr) &&
                       n == config.size();
            });
            if (WaitForSingleObject(writer.native_handle(), 10000) != WAIT_OBJECT_0) {
                CancelSynchronousIo(writer.native_handle());
                terminate();
            }
            writer.join();
            output.reset();
            require(sent, "内核读取配置失败");
        }
        if (checkOnly) {
            DWORD code = 1;
            // Drain while waiting, including the final bytes after exit. Bound both
            // time and memory even if a malformed rule set produces many warnings.
            const auto until = GetTickCount64() + 15000;
            string messages;
            for (;;) {
                require(GetTickCount64() < until, "内核配置自检超时");
                const auto status = WaitForSingleObject(child.get(), report ? 5 : 15000);
                if (report) {
                    DWORD available = 0;
                    if (PeekNamedPipe(report.get(), nullptr, 0, nullptr, &available, nullptr)) {
                        if (available) {
                            char buffer[16384];
                            DWORD count = 0;
                            require(ReadFile(report.get(), buffer, std::min<DWORD>(available, sizeof buffer),
                                             &count, nullptr) &&
                                        count,
                                    "无法读取内核自检结果");
                            if (messages.size() + count > 1024 * 1024)
                                throw std::runtime_error("订阅分流加载失败，内核自检警告过多");
                            messages.append(buffer, count);
                            continue;
                        }
                    } else {
                        require(GetLastError() == ERROR_BROKEN_PIPE, "无法读取内核自检结果");
                    }
                }
                if (status == WAIT_OBJECT_0)
                    break;
                require(status == WAIT_TIMEOUT, "内核自检失败");
            }
            require(GetExitCodeProcess(child.get(), &code) != 0, "无法获取内核自检结果");
            if (core.concord) {
                ConcordBackend::checkReport(messages);
                require(code == 0, "Concord 配置自检未通过");
                return;
            }
            if (report)
                checkRoutingReport(*routed, messages, code != 0);
            require(code == 0, "Mihomo 配置自检未通过，请检查节点参数");
        }
    }
};

bool validSegment(const string& name) {
    // WinHTTP and URL parsers may normalize dot segments even when percent encoded.
    return !name.empty() && name != "." && name != "..";
}

Json standard(const string& yaml) {
    constexpr auto error = "需要由 MaoLink 生成的标准节点配置";
    require(!yaml.empty() && yaml.size() <= maxConfig, error);
    auto data = Json::parse(yaml, nullptr, false);
    require(data.is_object() && data.contains("proxies"), error);
    // The exporter enforces positive lists of protocols and nested options. A raw
    // subscription must never be allowed to supply its own listeners or filesystem paths.
    const auto files = mx::runtimeFiles(data.at("proxies"), false);
    require(files.yaml == yaml, error);
    for (const auto& node : data.at("proxies"))
        require(validSegment(node.at("name").get_ref<const string&>()), "节点名称不能是 . 或 ..");
    return data;
}

bool selectable(const Json& group) {
    return group.at("type") == "select" || group.at("type") == "url-test";
}

void validateMode(const string& mode) {
    require(mode == "rule" || mode == "global" || mode == "direct", "未知的代理模式");
}

int availablePort(int port, bool needsUdp = false) {
    for (int attempt = 0; attempt < 5; ++attempt) {
        LoopbackPort tcp(SOCK_STREAM, port);
        require(tcp.port(), port ? "本地代理端口已被占用或不可用，请更换端口" : "无法分配控制端口");
        if (!needsUdp || LoopbackPort(SOCK_DGRAM, tcp.port()).port())
            return tcp.port();
        if (port)
            break; // Only the offline tests can request a different ephemeral port.
    }
    throw std::runtime_error("本地代理 UDP 端口已被占用或不可用，请更换端口");
}

template <typename Table, typename Match>
int countUdp(ULONG family, DWORD pid, Match match) {
    DWORD bytes = 0;
    std::vector<BYTE> buffer;
    for (int attempt = 0;; ++attempt) {
        const auto result = GetExtendedUdpTable(buffer.data(), &bytes, FALSE, family, UDP_TABLE_OWNER_PID, 0);
        if (result == NO_ERROR)
            break;
        if (result != ERROR_INSUFFICIENT_BUFFER || !bytes || attempt >= 2)
            return -1;
        buffer.resize(bytes);
    }
    const auto table = reinterpret_cast<const Table*>(buffer.data());
    int count = 0;
    for (DWORD i = 0; i < table->dwNumEntries; ++i) {
        const auto& row = table->table[i];
        if (row.dwOwningPid == pid && match(row))
            ++count;
    }
    return count;
}

bool ownsUdpPort(DWORD pid, int port) {
    return countUdp<MIB_UDPTABLE_OWNER_PID>(AF_INET, pid, [port](const auto& row) {
        return row.dwLocalAddr == htonl(INADDR_LOOPBACK) && ntohs(static_cast<u_short>(row.dwLocalPort)) == port;
    }) > 0;
}

// A successful bind probe is insufficient. Require all listeners to belong to the
// process we started before sending its controller secret or enabling system proxy.
bool ownsListeners(DWORD pid, int port, int controller, bool needsUdp) {
    DWORD bytes = 0;
    GetExtendedTcpTable(nullptr, &bytes, FALSE, AF_INET, TCP_TABLE_OWNER_PID_LISTENER, 0);
    std::vector<BYTE> buffer(bytes);
    if (!bytes || GetExtendedTcpTable(buffer.data(), &bytes, FALSE, AF_INET, TCP_TABLE_OWNER_PID_LISTENER, 0))
        return false;
    auto table = reinterpret_cast<PMIB_TCPTABLE_OWNER_PID>(buffer.data());
    bool mixed = false, api = false;
    for (DWORD i = 0; i < table->dwNumEntries; ++i) {
        auto& row = table->table[i];
        if (row.dwOwningPid != pid)
            continue;
        if (row.dwLocalAddr != htonl(INADDR_LOOPBACK))
            return false;
        int p = ntohs(static_cast<u_short>(row.dwLocalPort));
        if (p == port)
            mixed = true;
        if (p == controller)
            api = true;
    }
    return mixed && api && (!needsUdp || ownsUdpPort(pid, port));
}

bool tunActive() {
    ULONG size = 16384;
    std::vector<BYTE> buf(size);
    for (int i = 0; i < 3; ++i) {
        auto adapters = reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buf.data());
        ULONG result = GetAdaptersAddresses(AF_INET, 0, nullptr, adapters, &size);
        if (result == ERROR_BUFFER_OVERFLOW) {
            buf.resize(size);
            continue;
        }
        if (result != NO_ERROR)
            return false;
        for (auto a = adapters; a; a = a->Next) {
            if (a->FriendlyName && wcscmp(a->FriendlyName, L"MaoLink") == 0 && a->OperStatus == IfOperStatusUp &&
                a->FirstUnicastAddress)
                return true;
        }
        break;
    }
    return false;
}

wstring encode(const string& text) {
    require(validSegment(text), "节点或代理组名称无效");
    wstring out;
    constexpr wchar_t digits[] = L"0123456789ABCDEF";
    for (unsigned char c : text) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-' ||
            c == '~')
            out += c;
        else {
            out += L'%';
            out += digits[c >> 4];
            out += digits[c & 15];
        }
    }
    return out;
}
} // namespace

struct Engine::Session {
    Process proc;
    Http http;
    int port = 0, controller = 0;
    wstring auth;
    std::vector<string> order;
    Exits exits;
    std::atomic<size_t> active = 0;
    std::unordered_set<string> names;
    Json groupTemplate;
    std::set<string> excluded;
    bool tunPrepared = false, tunRequested = false, guarded = false;
    std::mutex statsLock;
    std::shared_ptr<const Json> connectionsCache;
    ULONGLONG cacheTime = 0;
    Stats previous;
    ULONGLONG lastSample = GetTickCount64();

    Json request(const wstring& path, const wchar_t* method = L"GET", const Json& body = nullptr,
                 int timeout = 3000) const {
        if (proc.remote)
            return proc.remote->request(path, method, body, timeout);
        constexpr auto error = "本机内核控制器请求失败";
        require(proc.alive(), "代理内核未运行");
        Http connection(WinHttpConnect(http.get(), L"127.0.0.1", static_cast<INTERNET_PORT>(controller), 0));
        require(connection != nullptr, error);
        Http req(WinHttpOpenRequest(connection.get(), method, path.c_str(), nullptr, WINHTTP_NO_REFERER,
                                    WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_ESCAPE_DISABLE));
        DWORD disable = WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
        require(req && WinHttpSetOption(req.get(), WINHTTP_OPTION_DISABLE_FEATURE, &disable, sizeof disable) &&
                    WinHttpSetTimeouts(req.get(), 1000, 1000, timeout, timeout),
                error);
        auto data = body.is_null() ? string() : body.dump();
        auto n = static_cast<DWORD>(data.size());
        require(WinHttpSendRequest(req.get(), auth.c_str(), static_cast<DWORD>(-1), n ? data.data() : nullptr, n,
                                   n, 0) &&
                    WinHttpReceiveResponse(req.get(), nullptr),
                error);
        DWORD status = 0, size = sizeof status;
        require(WinHttpQueryHeaders(req.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr,
                                    &status, &size, nullptr) &&
                    status >= 200 && status < 300,
                error);
        string result;
        for (;;) {
            char buf[16384];
            DWORD count = 0;
            require(WinHttpReadData(req.get(), buf, sizeof buf, &count) != 0, error);
            if (!count)
                break;
            require(result.size() + count <= 24 * 1024 * 1024, "内核响应过大");
            result.append(buf, count);
        }
        if (result.empty())
            return Json::object();
        auto value = Json::parse(result, nullptr, false);
        require(value.is_object(), "内核响应格式错误");
        return value;
    }

    const string& current() const { return order[active.load()]; }
    Json selector() const { return request(L"/proxies/" + encode(current())); }

    std::vector<Group> groups() const {
        auto result = request(L"/proxies");
        const auto& proxies = result.at("proxies");
        std::vector<Group> groups;
        for (auto& name : order) {
            const auto& item = proxies.at(name);
            groups.push_back({name, item.at("type"), item.value("now", ""),
                              item.at("all").get<std::vector<string>>(), item.value("fixed", "")});
        }
        return groups;
    }

    void choose(const string& selector, const string& name) const {
        const auto path = L"/proxies/" + encode(selector);
        request(path, L"PUT", {{"name", name}});
        auto status = request(path);
        require(status.value("now", "") == name &&
                    (status.value("type", "") != "URLTest" || status.value("fixed", "") == name),
                "无法确认节点切换结果");
    }

    void enableTun() {
        require(!tunActive(), "MaoLink 虚拟网卡已在使用");
        tunRequested = true;
        request(L"/configs", L"PATCH", {{"tun", {{"enable", true}}}}, 6000);
        for (int i = 0; i < 15; ++i) {
            Sleep(200);
            if (tunActive() && request(L"/configs").at("tun").value("enable", false)) {
                if (guarded)
                    request(L"/maolink/guard-tun", L"POST", nullptr, 6000);
                return;
            }
        }
        throw std::runtime_error(proc.remote ? "TUN 启动失败，请检查服务状态和虚拟网卡驱动"
                                             : "TUN 启动失败，请使用服务模式或以管理员身份运行，并检查网卡驱动");
    }

    void close() noexcept {
        if (tunRequested && proc.alive()) {
            try {
                request(L"/configs", L"PATCH", {{"tun", {{"enable", false}}}}, 2500);
            } catch (...) { /* terminating the job closes the adapter even if the API is unavailable */
            }
        }
        proc.terminate();
    }
};

Engine::~Engine() {
    stop();
}
void Engine::stop() noexcept {
    std::lock_guard guard(controls_);
    stopLocked();
}
void Engine::cancelProxyStart() noexcept {
    std::lock_guard guard(controls_);
    if (auto s = session_.exchange(nullptr)) {
        if (s->guarded && !s->tunPrepared && s->proc.remote)
            s->proc.remote->stop(true);
        s->close();
    }
}
void Engine::stopLocked() noexcept {
    if (auto s = session_.exchange(nullptr))
        s->close();
}
bool Engine::running() const noexcept {
    auto s = session_.load();
    return s && s->proc.alive();
}
UdpEndpoints Engine::udpEndpoints() const {
    // Only called for an explicit diagnostic export. Never keep addresses or ports.
    const auto s = session_.load();
    if (!s || !s->proc.alive())
        return {};
    const auto pid = s->proc.pid();
    const auto any = [](const auto&) { return true; };
    const UdpEndpoints counts{countUdp<MIB_UDPTABLE_OWNER_PID>(AF_INET, pid, any),
                              countUdp<MIB_UDP6TABLE_OWNER_PID>(AF_INET6, pid, any)};
    return s->proc.alive() ? counts : UdpEndpoints{};
}
std::shared_ptr<Engine::Session> Engine::live() const {
    auto s = session_.load();
    require(s && s->proc.alive(), "请先启动代理内核");
    return s;
}

void Engine::setCore(const CoreImage& image) {
    std::lock_guard guard(controls_);
    image_ = image;
}
void Engine::check(const string& yaml) const {
    std::lock_guard guard(controls_);
    const auto config = standard(yaml);
    Process().launch(VerifiedCore(image_), testHome_, CoreController::configuration(config), LaunchMode::Validate);
}

void Engine::start(const string& yaml, int port, const string& mode, bool tun, const Json& overlay,
                   const string& group, bool deferTun, const std::set<string>& excluded, bool unifiedDelay,
                   const Json& nodeDns, const Json& policy, const string& primary, bool validateOnly,
                   const RuntimeOptions& opts, bool protectNetwork, const string& requiredNode,
                   const string& requiredType, bool proxyOnlyWarmup, bool requireAutoCandidate) {
    std::lock_guard guard(controls_);
    if (!testHome_.empty() && port == 0)
        port = availablePort(0, !image_.isConcord());
    require(port >= 1024 && port <= 65535, "混合代理端口应在 1024 至 65535 之间");
    validateMode(mode);
    const bool service = testHome_.empty() && serviceMode::enabled();
    require(!protectNetwork || validateOnly || service, "严格防泄漏需要使用 Windows 服务模式");
    auto config = standard(yaml);
    auto geo = routing(config, overlay);
    auto s = std::make_shared<Session>();
    s->guarded = protectNetwork;
    auto& selectors = config.at("proxy-groups");
    const size_t publicCount = selectors.size();
    if (std::any_of(selectors.begin(), selectors.end(), [](const auto& g) { return g.at("type") != "select"; })) {
        s->groupTemplate = selectors;
        s->excluded = excluded;
        filterAutomaticGroups(selectors, excluded, config.at("proxies"));
    }
    VerifiedCore core(image_);
    s->http.reset(WinHttpOpen(L"MaoLink", WINHTTP_ACCESS_TYPE_NO_PROXY, nullptr, nullptr, 0));
    require(s->http != nullptr, "无法初始化本机控制器");
    s->port = port;
    for (int i = 0; i < 5; ++i) {
        s->controller = availablePort(0);
        if (s->controller != port)
            break;
    }
    require(s->controller != port, "无法分配独立的控制端口");
    const auto secret = randomId();
    s->auth = L"Authorization: Bearer " + wstring(secret.begin(), secret.end()) +
              L"\r\nContent-Type: application/json\r\n";
    // Filtered copies of shared selectors are internal to automatic paths.
    bool kernelSelection = false;
    for (size_t i = 0; i < publicCount; ++i) {
        const auto& selector = selectors.at(i);
        if (!selectable(selector))
            continue;
        kernelSelection |= selector.at("type") == "url-test";
        if (selector.at("name") == group)
            s->active = s->order.size();
        s->order.push_back(selector.at("name"));
    }
    require(!s->order.empty(), "订阅分流加载失败，配置中没有可用的选择组");
    s->names.reserve(config.at("proxies").size());
    for (const auto& node : config.at("proxies"))
        s->names.emplace(node.at("name").get_ref<const string&>());
    const bool automaticOnly = overlay.contains("proxy-groups") && !overlay.at("proxy-groups").empty() &&
                               publicCount > overlay.at("proxy-groups").size();
    s->exits = addPolicy(config, policy, s->order, primary, s->current(), automaticOnly);
    config["mixed-port"] = port;
    config["mode"] = mode;
    config["external-controller"] = "127.0.0.1:" + std::to_string(s->controller);
    config["secret"] = secret;
    config["geo-auto-update"] = false;
    config["unified-delay"] = unifiedDelay;
    config["find-process-mode"] = "always";
    config["profile"] = {{"store-selected", false}, {"store-fake-ip", false}};
    if (tun) {
        s->tunPrepared = true;
        config["tun"] = {{"enable", false},    {"device", "MaoLink"},           {"stack", "gvisor"},
                         {"auto-route", true}, {"auto-detect-interface", true}, {"dns-hijack", {"any:53"}}};
        config["dns"] = {{"enable", true},
                         {"enhanced-mode", "fake-ip"},
                         {"listen", ""},
                         {"nameserver", {"223.5.5.5", "119.29.29.29"}}};
    }
    applyNodeDns(config, nodeDns);
    opts.apply(config);
    const bool globalOnly = protectNetwork || proxyOnlyWarmup;
    if (globalOnly)
        proxyOnly(config, s->order, s->current(), s->exits.landing);
    // Check the exact graph after provider expansion, keyword filtering and
    // removal of direct targets. The broker must not arm WFP for a stale pin.
    const bool clientSelection = requireAutoCandidate && !kernelSelection;
    if (!requiredType.empty() || !requiredNode.empty() || clientSelection) {
        require(group == s->current(), "原代理组已变更，未自动重连，请重新选择");
        const auto& groups = config.at("proxy-groups");
        const auto it = std::find_if(groups.begin(), groups.end(), [&](const auto& g) {
            return g.at("name") == group;
        });
        require(it != groups.end(), "原代理组已变更，未自动重连，请重新选择");
        const auto type = it->at("type") == "url-test" ? "URLTest" : "Selector";
        require(requiredType.empty() || requiredType == type, "原代理组已变更，未自动重连，请重新选择");
        const auto& members = it->at("proxies");
        require(requiredNode.empty() || std::find(members.begin(), members.end(), requiredNode) != members.end(),
                "原节点已不在该组，请重新选择");
        // Client-side selection only probes leaves of the active group. Other
        // selectors remain available for manual use, even if all leaves are excluded.
        if (clientSelection)
            require(std::any_of(members.begin(), members.end(), [&](const auto& member) {
                        const auto& name = member.template get_ref<const string&>();
                        return s->names.contains(name) && !excluded.contains(name);
                    }), "没有符合优选条件的节点，请调整关键词或关闭优选");
    }
    if (protectNetwork || service)
        serviceMode::checkPolicy(config);
    const auto runtime = CoreController::configuration(config);
    require(runtime.size() <= 2 * maxConfig, "订阅分流加载失败，展开后的配置过大");
    Process().launch(core, testHome_, runtime, LaunchMode::Validate, geo,
                     overlay.empty() && policy.empty() ? nullptr : &config);
    if (validateOnly)
        return;
    require(!testHome_.empty() || (service == serviceMode::enabled() && !serviceMode::operationPending()),
            "运行模式已变更，请稍后重试");
    stopLocked();
    // Mihomo binds the mixed port for both transports. Check before requesting
    // persistent WFP filters. Concord uses per-association UDP relay ports.
    const bool needsUdp = !core.concord;
    availablePort(port, needsUdp);
    const auto launchMode = protectNetwork ? LaunchMode::ProtectedService
                            : service      ? LaunchMode::Service
                                           : LaunchMode::User;
    s->proc.launch(core, testHome_, runtime, launchMode, geo);
    try {
        const auto until = GetTickCount64() + 12000;
        while (!ownsListeners(s->proc.pid(), port, s->controller, needsUdp)) {
            require(s->proc.alive(), "代理内核在监听前退出");
            require(GetTickCount64() < until, "无法确认本机混合代理和控制端口，请检查端口占用");
            Sleep(75);
        }
        s->proc.profile.close();
        const auto cfg = s->request(L"/configs");
        require(CoreController::matches(cfg, port, globalOnly ? "global" : mode), "内核监听设置与请求不符");
        const auto liveProxies = s->request(L"/proxies");
        size_t groupIndex = 0;
        for (const auto& item : config.at("proxy-groups")) {
            ++groupIndex;
            const auto& name = item.at("name").get_ref<const string&>();
            const auto& proxies = liveProxies.at("proxies");
            if (!proxies.contains(name) || !proxies.at(name).contains("all") ||
                item.at("proxies") != proxies.at(name).at("all"))
                throw std::runtime_error("订阅分流加载失败，第 " + std::to_string(groupIndex) + " 个代理组" +
                                         diagnosticName(name) + " 的实际节点与配置不一致");
        }
        // A rule can itself name GLOBAL. Its default first entry may be DIRECT,
        // so keep it pinned to the active selector even outside global mode.
        s->choose("GLOBAL", s->exits.landing.empty() ? s->current() : s->exits.landing);
        if (tun && !deferTun)
            s->enableTun();
        session_.store(s);
    } catch (...) {
        s->close();
        throw;
    }
}

bool Engine::automaticGroupsChanged(const std::set<string>& excluded) const {
    const auto s = live();
    if (s->groupTemplate.empty() || s->excluded == excluded)
        return false;
    auto leaves = Json::array();
    for (const auto& name : s->names)
        leaves.push_back({{"name", name}});
    auto before = s->groupTemplate, after = before;
    filterAutomaticGroups(after, excluded, leaves);
    filterAutomaticGroups(before, s->excluded, leaves);
    return before != after;
}

void Engine::enableTun() {
    std::lock_guard guard(controls_);
    auto s = live();
    require(s->tunPrepared, "当前会话没有准备 TUN，请重新连接");
    if (s->tunRequested)
        return;
    try {
        s->enableTun();
    } catch (...) {
        stopLocked();
        throw;
    }
}

std::vector<Group> Engine::groups() const {
    return live()->groups();
}
string Engine::group() const {
    return live()->current();
}
void Engine::setGroup(const string& name) {
    std::lock_guard guard(controls_);
    auto s = live();
    auto found = std::find(s->order.begin(), s->order.end(), name);
    require(found != s->order.end(), "当前配置中找不到该代理组");
    s->choose(s->exits.via.empty() ? "GLOBAL" : s->exits.via, name);
    s->active = static_cast<size_t>(found - s->order.begin());
}
std::vector<string> Engine::nodes() const {
    return live()->selector().at("all").get<std::vector<string>>();
}
string Engine::selected() const {
    return live()->selector().at("now").get<string>();
}
string Engine::resolveNode(string name) const {
    auto s = live();
    for (int depth = 0; depth < 8 && !s->names.contains(name); ++depth) {
        auto next = s->request(L"/proxies/" + encode(name)).value("now", "");
        if (next.empty() || next == name)
            break;
        name = std::move(next);
    }
    return name;
}
void Engine::select(const string& name) {
    std::lock_guard guard(controls_);
    auto s = live();
    const auto members = s->selector().at("all").get<std::vector<string>>();
    require(std::find(members.begin(), members.end(), name) != members.end(), "当前代理组中找不到该节点");
    s->choose(s->current(), name);
}
void Engine::clearSelection(const string& name) {
    std::lock_guard guard(controls_);
    auto s = live();
    const auto& target = name.empty() ? s->current() : name;
    require(std::find(s->order.begin(), s->order.end(), target) != s->order.end(), "无法找到该代理组");
    const auto path = L"/proxies/" + encode(target);
    auto state = s->request(path);
    if (state.at("type") != "URLTest" || state.value("fixed", "").empty())
        return;
    s->request(path, L"DELETE");
    require(s->request(path).value("fixed", "").empty(), "无法解除测速组的节点锁定");
}
void Engine::setMode(const string& mode) {
    std::lock_guard guard(controls_);
    validateMode(mode);
    auto s = live();
    require(!s->guarded || mode == "global", "严格防泄漏连接使用全局代理模式");
    if (mode == "global")
        s->choose("GLOBAL", s->exits.landing.empty() ? s->current() : s->exits.landing);
    // A timeout can occur after the core has applied the PATCH. Only a read
    // of the requested mode can confirm it. Never retry the write or trust
    // the previous mode while a delayed request might still take effect.
    try {
        s->request(L"/configs", L"PATCH", {{"mode", mode}});
    } catch (...) {
        // The same read-back protocol covers a lost PATCH response.
    }
    for (int attempt = 0; attempt < 2; ++attempt) {
        try {
            const auto actual = s->request(L"/configs").at("mode").get<string>();
            if (!testHome_.empty() && testModeRead_)
                testModeRead_(actual);
            if (actual == mode)
                return;
        } catch (...) {
            // A transient control error is recoverable on the second read.
        }
    }
    stopLocked();
    throw std::runtime_error("无法确认代理模式，已停止内核。请核对模式后重新连接");
}
int Engine::delay(const string& name, bool http) const {
    auto s = live();
    require(s->names.contains(name), "当前配置中找不到该节点");
    try {
        auto result = s->request(L"/proxies/" + encode(name) + L"/delay?timeout=5000&url=" +
                                     (http ? L"http" : L"https") + L"%3A%2F%2Fwww.gstatic.com%2Fgenerate_204",
                                 L"GET", nullptr, 6500);
        int ms = result.value("delay", 0);
        if (ms > 0)
            return ms;
    } catch (const std::runtime_error&) { /* a failed probe returns a non-2xx status */
    }
    return -1;
}
int Engine::landingDelay() const {
    auto s = live();
    require(!s->exits.landing.empty(), "请先启用并保存落地代理");
    try {
        auto json = s->request(L"/proxies/" + encode(s->exits.landing) +
                                   L"/delay?timeout=6000&url=https%3A%2F%2Fwww.gstatic.com%2Fgenerate_204",
                               L"GET", nullptr, 7500);
        return json.value("delay", -1);
    } catch (...) {
        return -1;
    }
}
std::shared_ptr<const Json> Engine::activeConnections(bool allowCached) const {
    auto s = live();
    if (allowCached) {
        std::lock_guard guard(s->statsLock);
        if (s->connectionsCache && GetTickCount64() - s->cacheTime <= 1200)
            return s->connectionsCache;
    }
    return std::make_shared<const Json>(s->request(L"/connections"));
}
void Engine::closeConnection(const string& id) {
    require(!id.empty() && id.size() <= 80 && id.find_first_not_of("0123456789abcdefABCDEF-") == string::npos,
            "无效的连接编号");
    auto s = live();
    s->request(L"/connections/" + encode(id), L"DELETE");
    std::lock_guard guard(s->statsLock);
    s->connectionsCache.reset();
}
void Engine::closeConnections() const {
    auto s = live();
    s->request(L"/connections", L"DELETE");
    std::lock_guard guard(s->statsLock);
    s->connectionsCache.reset();
}
Stats Engine::stats(bool shareDetails) const {
    auto s = live();
    std::lock_guard guard(s->statsLock);
    auto response = s->request(L"/connections");
    const auto now = GetTickCount64();
    const double elapsed = static_cast<double>(std::max<ULONGLONG>(1, now - s->lastSample)) / 1000.0;
    Stats next;
    next.connections = static_cast<std::int64_t>(response.at("connections").size());
    next.upTotal = response.at("uploadTotal");
    next.downTotal = response.at("downloadTotal");
    next.up = static_cast<std::int64_t>(std::max<std::int64_t>(0, next.upTotal - s->previous.upTotal) / elapsed);
    next.down =
        static_cast<std::int64_t>(std::max<std::int64_t>(0, next.downTotal - s->previous.downTotal) / elapsed);
    s->lastSample = now;
    s->previous = next;
    next.captureFlows(response.at("connections"));
    s->connectionsCache = shareDetails ? std::make_shared<const Json>(std::move(response)) : nullptr;
    s->cacheTime = now;
    return next;
}
} // namespace ml
