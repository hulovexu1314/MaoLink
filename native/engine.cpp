#include "engine.hpp"
#include "package.hpp"
#include "service_mode.hpp"
#include "node_dns.hpp"
#include "policy.hpp"
#include "routing.hpp"
#include "groups.hpp"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <bcrypt.h>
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

constexpr auto coreFile = L"mihomo-windows-amd64-compatible-v1.19.35.exe";
constexpr auto coreDigest = "c9fd94ddd922bbf0151d046f3b3db4f4be02da9f8bfc32cf288acde0cd507f27";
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
    bool sing = false, trustedForService = false;

    explicit VerifiedCore(const CoreImage& build) {
        sing = build.singBox();
        trustedForService = !sing && build.bundled();
        const auto root = ml::package::root();
        require(!root.isEmpty(), "无法获取 MaoLink 组件路径");
        resources = fs::path(root.toStdWString()) / L"core";
        path = sing              ? resources / L"sing-box.exe"
               : build.bundled() ? resources / coreFile
                                 : fs::path(build.file.toStdWString());
        const string expected = sing              ? ml::singBoxDigest
                                : build.bundled() ? coreDigest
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

class Process {
    fs::path dir;
    Handle job, child;

  public:
    std::unique_ptr<serviceMode::Lease> remote;
    ~Process() {
        terminate();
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
    void launch(const VerifiedCore& core, const wstring& testHome, const string& config, bool checkOnly,
                Geography geo = {}, const Json* routed = nullptr, bool guarded = false) {
        // Validation and isolated tests always run with the caller's token.
        if (!checkOnly && testHome.empty() && serviceMode::enabled()) {
            require(core.trustedForService, "服务模式仅支持内置 Mihomo，请选择用户模式或切换到内置内核");
            remote = serviceMode::launch(config, guarded);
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
        if (checkOnly && routed) {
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
        wstring cmd = L"\"" + core.path.wstring() + L"\" -d . -f -";
        if (core.sing)
            cmd = L"\"" + core.path.wstring() + (checkOnly ? L"\" check -c stdin" : L"\" run -c stdin");
        else if (checkOnly)
            cmd += L" -t";
        auto env = environment();
        require(CreateProcessW(core.path.c_str(), cmd.data(), nullptr, nullptr, TRUE,
                               CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT | CREATE_UNICODE_ENVIRONMENT,
                               env.data(), dir.c_str(), &si.StartupInfo, &process) != 0,
                "无法启动代理内核");
        child.reset(process.hProcess);
        CloseHandle(process.hThread);
        input.reset();
        sink.reset();

        // mihomo -f - consumes stdin. Neither credentials nor the controller secret are
        // present in the command line or any temporary plaintext configuration.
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
            if (report)
                checkRoutingReport(*routed, messages, code != 0);
            require(code == 0, core.sing ? "sing-box 配置自检未通过，请检查节点和 DNS 或使用 Mihomo"
                                         : "mihomo 配置自检未通过，请检查节点参数");
        }
    }
};

bool validSegment(const string& name) {
    // WinHTTP and URL parsers may normalize dot segments even when percent encoded.
    return !name.empty() && name != "." && name != "..";
}

Json standard(const string& yaml, string* box = nullptr) {
    constexpr auto error = "需要由 MaoLink 生成的标准节点配置";
    require(!yaml.empty() && yaml.size() <= maxConfig, error);
    auto data = Json::parse(yaml, nullptr, false);
    require(data.is_object() && data.contains("proxies"), error);
    // The exporter enforces positive lists of protocols and nested options. A raw
    // subscription must never be allowed to supply its own listeners or filesystem paths.
    auto files = mx::runtimeFiles(data.at("proxies"), box != nullptr);
    require(files.yaml == yaml, error);
    if (box)
        *box = std::move(files.singbox);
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

int availablePort(int port) {
    WSADATA data{};
    require(WSAStartup(MAKEWORD(2, 2), &data) == 0, "网络组件初始化失败");
    struct Socket {
        SOCKET fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        ~Socket() {
            if (fd != INVALID_SOCKET)
                closesocket(fd);
            WSACleanup();
        }
    } s;
    BOOL exclusive = TRUE;
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(static_cast<u_short>(port));
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    int len = sizeof addr;
    require(s.fd != INVALID_SOCKET &&
                setsockopt(s.fd, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<char*>(&exclusive),
                           sizeof exclusive) == 0 &&
                bind(s.fd, reinterpret_cast<sockaddr*>(&addr), len) == 0 &&
                getsockname(s.fd, reinterpret_cast<sockaddr*>(&addr), &len) == 0,
            port ? "本地代理端口已被占用或不可用，请更换端口" : "无法分配控制端口");
    return ntohs(addr.sin_port);
}

// A successful bind probe is insufficient. Require both sockets to belong to the
// process we started before sending its controller secret or enabling system proxy.
bool ownsListeners(DWORD pid, int port, int controller) {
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
    return mixed && api;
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
    bool tunPrepared = false, tunRequested = false, sing = false, guarded = false;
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
void Engine::stopLocked() noexcept {
    if (auto s = session_.exchange(nullptr))
        s->close();
}
bool Engine::running() const noexcept {
    auto s = session_.load();
    return s && s->proc.alive();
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
    standard(yaml);
    Process().launch(VerifiedCore(image_.singBox() ? CoreImage{} : image_), testHome_, yaml, true);
}

void Engine::start(const string& yaml, int port, const string& mode, bool tun, const Json& overlay,
                   const string& group, bool deferTun, const std::set<string>& excluded, bool unifiedDelay,
                   const Json& nodeDns, const Json& policy, const string& primary, bool validateOnly,
                   const RuntimeOptions& opts, bool protectNetwork) {
    std::lock_guard guard(controls_);
    require(port >= 1024 && port <= 65535, "混合代理端口应在 1024 至 65535 之间");
    validateMode(mode);
    string baseBox;
    auto config = standard(yaml, image_.singBox() ? &baseBox : nullptr);
    require(!tun || !image_.singBox(), "TUN 模式请使用 Mihomo，或切换为系统代理或仅本地端口");
    auto geo = routing(config, overlay);
    auto s = std::make_shared<Session>();
    s->sing = image_.singBox();
    s->guarded = protectNetwork;
    require(!protectNetwork || (validateOnly || (serviceMode::enabled() && !s->sing && testHome_.empty())),
            "严格防泄漏需要内置 Mihomo 服务模式");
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
    for (size_t i = 0; i < publicCount; ++i) {
        const auto& selector = selectors.at(i);
        if (!selectable(selector))
            continue;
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
    if (protectNetwork)
        proxyOnly(config, s->order, s->current(), s->exits.landing);
    if (protectNetwork || (serviceMode::enabled() && testHome_.empty() && !s->sing))
        serviceMode::checkPolicy(config);
    const auto runtime =
        s->sing ? makeSingBox(config, baseBox, s->order, s->current(), s->exits.via, s->exits.landing).dump()
                : config.dump();
    require(runtime.size() <= 2 * maxConfig, "订阅分流加载失败，展开后的配置过大");
    Process().launch(core, testHome_, runtime, true, geo,
                     s->sing || (overlay.empty() && policy.empty()) ? nullptr : &config);
    if (validateOnly)
        return;
    stopLocked();
    availablePort(port);
    s->proc.launch(core, testHome_, runtime, false, geo, nullptr, protectNetwork);
    try {
        const auto until = GetTickCount64() + 12000;
        while (!ownsListeners(s->proc.pid(), port, s->controller)) {
            require(s->proc.alive(), "代理内核在监听前退出");
            require(GetTickCount64() < until, "无法确认本机混合代理和控制端口，请检查端口占用");
            Sleep(75);
        }
        auto cfg = s->request(L"/configs");
        // sing-box's compatibility API returns zeroed listener metadata. The OS ownership
        // check above still verifies both loopback listeners for both cores.
        require(cfg.at("mode") == (protectNetwork ? "global" : mode) &&
                    (s->sing || (cfg.at("mixed-port") == port && cfg.at("allow-lan") == false &&
                                 cfg.at("bind-address") == "127.0.0.1" && cfg.at("tun").at("enable") == false)),
                "内核监听设置与请求不符");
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
        if (!s->sing)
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
    if (mode == "global" && !s->sing)
        s->choose("GLOBAL", s->exits.landing.empty() ? s->current() : s->exits.landing);
    s->request(L"/configs", L"PATCH", {{"mode", mode}});
    require(s->request(L"/configs").at("mode") == mode, "无法确认当前代理模式");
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
