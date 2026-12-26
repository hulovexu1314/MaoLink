// WinHTTP transport and public address validation adapted from native-export/network.cpp.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <winhttp.h>
#include "account_detail.hpp"
#include "account_provider.hpp"
#include "plan_usage.hpp"
#include "service_link.hpp"
#include <algorithm>
#include <sstream>
#include <string_view>
#include <chrono>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>

#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "advapi32.lib")

namespace account {
using mx::Json;
using mx::widen;
namespace {
constexpr size_t maxBody = 12 * 1024 * 1024;
constexpr char badAddress[] = "请使用有效的公网 HTTPS 地址。";
constexpr char connectionError[] = "无法连接服务，请检查网络、服务地址和 HTTPS 证书。";
constexpr char invalidReply[] = "服务返回的数据格式不正确，请核对服务地址。";

struct Url {
    std::wstring host, path;
    INTERNET_PORT port = INTERNET_DEFAULT_HTTPS_PORT;

    std::wstring base() const {
        std::wstring value = L"https://" + host;
        if (port != INTERNET_DEFAULT_HTTPS_PORT)
            value += L":" + std::to_wstring(port);
        return value + path;
    }
};

bool isPublic(const IN_ADDR& ip) {
    const auto n = ntohl(ip.s_addr);
    const auto a = n >> 24, b = (n >> 16) & 255, c = (n >> 8) & 255;
    return a != 0 && a != 10 && a != 127 && a < 224 && !(a == 100 && b >= 64 && b <= 127) &&
           !(a == 169 && b == 254) && !(a == 172 && b >= 16 && b <= 31) &&
           !(a == 192 && (b == 168 || (b == 0 && (c == 0 || c == 2)) || (b == 88 && c == 99))) &&
           !(a == 198 && (b == 18 || b == 19 || (b == 51 && c == 100))) && !(a == 203 && b == 0 && c == 113);
}

// Parse a single HTTPS origin and origin-form request target. Never pass a
// second, independently parsed authority to WinHTTP.
Url parseUrl(const std::wstring& value, bool base) {
    if (value.size() < 9 || value.size() > (base ? 2048u : 4096u) || _wcsnicmp(value.c_str(), L"https://", 8) != 0)
        throw std::runtime_error(badAddress);
    for (wchar_t ch : value) {
        if (ch <= 32 || ch > 126 || ch == L'\\' || ch == L'#' || (base && ch == L'?'))
            throw std::runtime_error(badAddress);
    }
    const auto slash = value.find(L'/', 8);
    const auto authority = value.substr(8, slash == std::wstring::npos ? slash : slash - 8);
    const auto colon = authority.find(L':');
    Url u;
    u.host = authority.substr(0, colon);
    if (colon != std::wstring::npos) {
        const auto digits = authority.substr(colon + 1);
        if (digits.empty() || digits.size() > 5 || digits.find_first_not_of(L"0123456789") != std::wstring::npos)
            throw std::runtime_error(badAddress);
        unsigned port = 0;
        for (wchar_t d : digits)
            port = port * 10 + (d - L'0');
        if (port == 0 || port > 65535)
            throw std::runtime_error(badAddress);
        u.port = static_cast<INTERNET_PORT>(port);
    }
    if (u.host.empty() || u.host.size() > 253 || u.host.find(L'.') == std::wstring::npos || u.host.back() == L'.')
        throw std::runtime_error(badAddress);
    for (auto& ch : u.host)
        if (ch >= L'A' && ch <= L'Z')
            ch += L'a' - L'A';
    IN_ADDR literal{};
    if (InetPtonW(AF_INET, u.host.c_str(), &literal) == 1) {
        if (!isPublic(literal))
            throw std::runtime_error(badAddress);
    } else {
        for (size_t i = 0; i < u.host.size();) {
            const auto end = u.host.find(L'.', i);
            const auto label = u.host.substr(i, end - i);
            if (label.empty() || label.size() > 63 || label.front() == L'-' || label.back() == L'-' ||
                label.find_first_not_of(L"abcdefghijklmnopqrstuvwxyz0123456789-") != std::wstring::npos)
                throw std::runtime_error(badAddress);
            if (end == std::wstring::npos) {
                if (label == L"localhost" || label == L"local" || label == L"internal" ||
                    label.find_first_of(L"abcdefghijklmnopqrstuvwxyz") == std::wstring::npos ||
                    label.compare(0, 2, L"0x") == 0)
                    throw std::runtime_error(badAddress);
                break;
            }
            i = end + 1;
        }
    }
    u.path = slash == std::wstring::npos ? L"/" : value.substr(slash);
    if (u.path.compare(0, 2, L"//") == 0)
        throw std::runtime_error(badAddress);
    if (base) {
        while (!u.path.empty() && u.path.back() == L'/')
            u.path.pop_back();
        u.path += L'/';
        if (u.path.find(L"/../") != std::wstring::npos || u.path.find(L"/./") != std::wstring::npos)
            throw std::runtime_error(badAddress);
    }
    return u;
}

struct Winsock {
    Winsock() {
        WSADATA data{};
        if (WSAStartup(MAKEWORD(2, 2), &data))
            throw std::runtime_error(connectionError);
    }
    ~Winsock() { WSACleanup(); }
};

std::wstring publicAddress(const std::wstring& host) {
    IN_ADDR literal{};
    if (InetPtonW(AF_INET, host.c_str(), &literal) == 1) {
        if (!isPublic(literal))
            throw std::runtime_error(badAddress);
        return host;
    }
    ADDRINFOW hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    PADDRINFOW addresses = nullptr;
    const int code = GetAddrInfoW(host.c_str(), nullptr, &hints, &addresses);
    std::unique_ptr<ADDRINFOW, decltype(&FreeAddrInfoW)> cleanup(addresses, FreeAddrInfoW);
    if (!code) {
        for (auto p = addresses; p; p = p->ai_next) {
            if (p->ai_family != AF_INET || !p->ai_addr || p->ai_addrlen < sizeof(SOCKADDR_IN))
                continue;
            const auto& ip = reinterpret_cast<const SOCKADDR_IN*>(p->ai_addr)->sin_addr;
            wchar_t buf[INET_ADDRSTRLEN]{};
            if (isPublic(ip) && InetNtopW(AF_INET, &ip, buf, INET_ADDRSTRLEN))
                return buf;
        }
    }
    throw std::runtime_error("服务地址无法解析到公网 IPv4 地址，请检查网络。");
}

using Handle = std::unique_ptr<void, decltype(&WinHttpCloseHandle)>;
Handle checked(HINTERNET handle) {
    if (!handle)
        throw std::runtime_error(connectionError);
    return Handle(handle, WinHttpCloseHandle);
}
void option(HINTERNET handle, DWORD key, DWORD value) {
    if (!WinHttpSetOption(handle, key, &value, sizeof(value)))
        throw std::runtime_error(connectionError);
}

std::string download(const Url& u, Request& request, const Transport& transport, int timeout,
                     Json* subscriptionUsage = nullptr) {
    request.url = u.base();
    if (transport) {
        auto out = transport(request);
        if (out.body.size() > maxBody)
            throw std::runtime_error(invalidReply);
        if (subscriptionUsage)
            *subscriptionUsage = ml::plan::parse(QString::fromStdWString(out.subscriptionUserinfo));
        return std::move(out.body);
    }
    const auto deadline = GetTickCount64() + timeout;
    const auto remaining = [deadline]() {
        const auto now = GetTickCount64();
        if (now >= deadline)
            throw std::runtime_error("等待服务响应超时，请稍后重试。");
        return static_cast<int>(deadline - now);
    };
    Winsock winsock;
    auto ip = publicAddress(u.host);
    const auto agent = L"MaoLink/2";
    auto session = checked(
        WinHttpOpen(agent, WINHTTP_ACCESS_TYPE_NO_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    const int ms = remaining();
    if (!WinHttpSetTimeouts(session.get(), ms, ms, ms, ms))
        throw std::runtime_error(connectionError);
    option(session.get(), WINHTTP_OPTION_CONNECT_RETRIES, 1);
    auto connection = checked(WinHttpConnect(session.get(), u.host.c_str(), u.port, 0));
    auto req = checked(WinHttpOpenRequest(connection.get(), request.method.c_str(), u.path.c_str(), nullptr,
                                          WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                          WINHTTP_FLAG_SECURE | WINHTTP_FLAG_ESCAPE_DISABLE));
    // Pin DNS resolution to the filtered address. The connection's hostname
    // remains the original name for SNI, Host and certificate validation.
    if (ip != u.host && !WinHttpSetOption(req.get(), WINHTTP_OPTION_RESOLUTION_HOSTNAME, ip.data(),
                                          static_cast<DWORD>(ip.size() * sizeof(wchar_t))))
        throw std::runtime_error("系统不支持安全的服务地址校验，请使用 Windows 10 21H1 或更高版本。");
    option(req.get(), WINHTTP_OPTION_DISABLE_FEATURE,
           WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_AUTHENTICATION |
               WINHTTP_DISABLE_KEEP_ALIVE);
    option(req.get(), WINHTTP_OPTION_AUTOLOGON_POLICY, WINHTTP_AUTOLOGON_SECURITY_LEVEL_HIGH);
    option(req.get(), WINHTTP_OPTION_REDIRECT_POLICY, WINHTTP_OPTION_REDIRECT_POLICY_NEVER);
    option(req.get(), WINHTTP_OPTION_MAX_RESPONSE_HEADER_SIZE, 64 * 1024);
    const DWORD length = static_cast<DWORD>(request.body.size());
    if (!WinHttpSendRequest(req.get(), request.headers.c_str(), static_cast<DWORD>(request.headers.size()),
                            length ? request.body.data() : nullptr, length, length, 0))
        throw std::runtime_error(connectionError);
    option(req.get(), WINHTTP_OPTION_RECEIVE_TIMEOUT, remaining());
    if (!WinHttpReceiveResponse(req.get(), nullptr))
        throw std::runtime_error(connectionError);
    DWORD status = 0, bytes = sizeof(status);
    if (!WinHttpQueryHeaders(req.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             WINHTTP_HEADER_NAME_BY_INDEX, &status, &bytes, WINHTTP_NO_HEADER_INDEX) ||
        status < 200 || status >= 300)
        throw std::runtime_error("服务器未接受请求，请核对服务地址和登录状态。");
    if (subscriptionUsage) {
        wchar_t header[2049]{};
        DWORD size = sizeof(header);
        if (WinHttpQueryHeaders(req.get(), WINHTTP_QUERY_CUSTOM, L"Subscription-Userinfo", header, &size,
                                WINHTTP_NO_HEADER_INDEX))
            *subscriptionUsage = ml::plan::parse(QString::fromWCharArray(header));
    }
    std::string text;
    char buffer[16384];
    for (;;) {
        option(req.get(), WINHTTP_OPTION_RECEIVE_TIMEOUT, remaining());
        DWORD read = 0;
        if (!WinHttpReadData(req.get(), buffer, sizeof(buffer), &read))
            throw std::runtime_error(connectionError);
        if (!read)
            break;
        if (text.size() + read > maxBody)
            throw std::runtime_error("服务响应超过 12 MB，已停止接收。");
        text.append(buffer, read);
    }
    if (text.compare(0, 3, "\xef\xbb\xbf") == 0)
        text.erase(0, 3);
    return text;
}

struct ClearText {
    std::string& bytes;
    ~ClearText() {
        if (!bytes.empty())
            SecureZeroMemory(bytes.data(), bytes.size());
    }
};

Json parse(std::string text) {
    ClearText clear{text};
    auto result = Json::parse(
        text,
        [](int depth, Json::parse_event_t, Json&) {
            if (depth > 96)
                throw std::runtime_error(invalidReply);
            return true;
        },
        false);
    if (!result.is_object())
        throw std::runtime_error(invalidReply);
    return result;
}

bool truthy(const Json& obj, const char* key) {
    const auto it = obj.find(key);
    return it != obj.end() && !it->is_null() && *it != false && *it != 0 && *it != "";
}

bool acknowledged(const Json& value) {
    return value == true || value == 1 || value == "1" || value == "true" ||
           value == "success" || value == "ok" || value == 200 || value == "200";
}

std::string identifier(const Json& value) {
    if (value.is_string())
        return value.get<std::string>();
    return value.is_number_integer() ? value.dump() : std::string{};
}

// Transaction replies may contain a service envelope, a payload and a nested
// order. Check all layers before the UI may announce or act on a result.
bool checkTransaction(const std::string& op, const Json& reply, const Json& params) {
    const bool coupon = op == "coupon", create = op == "save", cancel = op == "cancel";
    const bool detail = op == "detail", checkout = op == "checkout";
    if (!coupon && !create && !cancel && !detail && !checkout && op != "transfer" && op != "withdraw")
        return false;
    const char* unknown = "操作结果未确认，请先查询最新状态，避免重复提交。";
    if (coupon)
        unknown = "无法确认优惠码有效，请重新核对。";
    else if (detail)
        unknown = "订单详情未确认，请重新查询。";
    else if (create || cancel || checkout)
        unknown = "订单操作结果未确认，请先查询订单，避免重复提交。";
    auto require = [&](bool ok) {
        if (!ok)
            throw std::runtime_error(unknown);
    };
    const auto& data = reply.contains("data") ? reply.at("data") : reply;
    const bool orderAction = create || detail || cancel || checkout;
    const auto& order = orderAction && data.contains("order") ? data.at("order") : data;
    const auto requested = params.contains("trade_no") ? identifier(params.at("trade_no")) : std::string{};
    bool confirmed = false;
    auto inspect = [&](const Json& obj) {
        require(obj.is_object() && !truthy(obj, "error"));
        if (orderAction && !create && obj.contains("trade_no"))
            require(!requested.empty() && identifier(obj.at("trade_no")) == requested);
        if (coupon && obj.contains("id") && obj.contains("code")) {
            require(truthy(obj, "id") && params.contains("code") && !identifier(obj.at("code")).empty() &&
                    identifier(obj.at("code")) == identifier(params.at("code")));
            confirmed = true;
        } else if (obj.contains("code")) {
            // Some service variants use 0 for a successful envelope. It
            // cannot by itself establish a completed operation.
            const auto& code = obj.at("code");
            require(code == 0 || code == "0" || acknowledged(code));
        }
        for (auto key : {"success", "status", "valid"}) {
            auto it = obj.find(key);
            if (it == obj.end())
                continue;
            if (orderAction && &obj == &order && obj.contains("trade_no") && std::string_view(key) == "status") {
                // A bare order's status 0 means awaiting payment. Only a
                // matching cancelled record is evidence of cancellation.
                const auto state = identifier(*it);
                if (state.size() == 1 && state[0] >= '0' && state[0] <= '4') {
                    if (create || checkout)
                        require(state != "2");
                    if (cancel) {
                        require(state == "2");
                        confirmed = true;
                    }
                    continue;
                }
                require(!detail);
            }
            require(acknowledged(*it));
            if (coupon || std::string_view(key) != "valid")
                confirmed = true;
        }
        if (checkout)
            for (auto key : {"url", "pay_url"})
                if (obj.contains(key) && !linkOf(obj.at(key)).isEmpty())
                    confirmed = true;
    };
    inspect(reply);
    if (&data != &reply) {
        if (data.is_object())
            inspect(data);
        else if (acknowledged(data) || (checkout && !linkOf(data).isEmpty()))
            confirmed = true;
        else
            require(create && !reply.contains("trade_no") && !createdOrderNumber(reply).empty());
    }
    if (&order != &data)
        inspect(order);
    if (detail)
        require(order.is_object() && order.contains("trade_no") && order.contains("status"));
    else if (create)
        require(!createdOrderNumber(reply).empty());
    else
        require(confirmed);
    return true;
}

void checkAction(const std::string& op, const Json& reply) {
    if (op != "deviceKick" && op != "newInvite" && op != "storeRedirect" && op != "register" &&
        op != "verify" && op != "forget")
        return;
    constexpr auto unknown = "操作结果未确认，请先查询最新状态。";
    for (auto key : {"status", "success"}) {
        if (auto it = reply.find(key); it != reply.end() && !acknowledged(*it))
            throw std::runtime_error(unknown);
    }
    const auto it = reply.find("data");
    const auto& value = it == reply.end() ? reply : *it;
    if (it != reply.end() && value.contains("status")) {
        const auto& nested = value.at("status");
        if (nested == "error" || nested == "failed" || nested == false)
            throw std::runtime_error(unknown);
    }
    if (value == false || value == "false" || value == "error" || value == "failed" ||
        (value.contains("success") && !acknowledged(value.at("success"))) || truthy(value, "error"))
        throw std::runtime_error(unknown);
}

std::string timestamp() {
    using namespace std::chrono;
    return std::to_string(duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count());
}

void encode(std::string& dest, const std::string& value) {
    if (value.size() > 64000 || value.find('\0') != std::string::npos || widen(value).size() > 16000)
        throw std::runtime_error("表单内容过长或格式无效。");
    constexpr char hex[] = "0123456789ABCDEF";
    for (unsigned char c : value) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '*' || c == '-' ||
            c == '.' || c == '_')
            dest += static_cast<char>(c);
        else if (c == ' ')
            dest += '+';
        else {
            dest += '%';
            dest += hex[c >> 4];
            dest += hex[c & 15];
        }
    }
}

// Use only the local session token and fixed protocol values, regardless of params.
void appendFields(std::string& output, const char* names, const std::string& token, const Json& params) {
    std::istringstream fields(names);
    for (std::string key; fields >> key;) {
        if (!output.empty())
            output += '&';
        if (key == "_time") {
            output += timestamp();
            continue;
        }
        output += key;
        output += '=';
        if (key == "token" || key == "usertoken") {
            if (token.empty())
                throw std::runtime_error("请先登录。");
            encode(output, token);
        } else if (key == "time")
            output += timestamp();
        else if (key == "language")
            output += "zh-CN";
        else if (key == "lang")
            output += "cn";
        else if (key == "v" || key == "version")
            output += ml::maomaoyunProtocol::spec().version;
        else if (key == "system")
            output += "windows";
        else {
            const auto it = params.find(key);
            if (it == params.end() || it->is_null() || *it == "") {
                if (key == "invite_code" || key == "coupon_code")
                    continue;
                throw std::runtime_error("请求缺少必要的表单内容。");
            }
            if (!it->is_string() && !it->is_number())
                throw std::runtime_error("表单字段格式无效。");
            if (it->is_string())
                encode(output, it->get_ref<const std::string&>());
            else
                encode(output, it->dump());
        }
    }
}

Request getRequest() {
    Request request;
    request.headers = L"Accept: application/json, text/plain, */*\r\n";
    return request;
}
} // namespace

std::string createdOrderNumber(const Json& reply) {
    std::string id;
    auto collect = [&](const Json& record) {
        if (!record.contains("trade_no"))
            return true;
        auto candidate = identifier(record.at("trade_no"));
        if (candidate.empty() || (!id.empty() && candidate != id))
            return false;
        id = std::move(candidate);
        return true;
    };
    const auto& data = reply.contains("data") ? reply.at("data") : reply;
    if (!collect(reply) || !collect(data) || (data.contains("order") && !collect(data.at("order"))))
        return {};
    if (id.empty() && !acknowledged(data)) {
        // A scalar has no field name to distinguish it from a message or
        // return code. Require a number-bearing ID and exclude short codes.
        id = identifier(data);
        if (id.size() < 4 || id.find_first_of("0123456789") == std::string::npos)
            return {};
    }
    constexpr std::string_view alnum = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789";
    if (id.empty() || id.size() > 256 || id == "0" || alnum.find(id.front()) == std::string_view::npos ||
        id.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-.") !=
            std::string::npos)
        return {};
    // Named identifiers can be alphabetic. Reserve protocol markers case
    // insensitively, and still verify the returned ID against order detail.
    auto marker = id;
    for (auto& c : marker)
        if (c >= 'A' && c <= 'Z')
            c = char(c - 'A' + 'a');
    for (auto reserved : {"ok", "true", "false", "null", "success", "error", "fail", "failed", "rejected"})
        if (marker == reserved)
            return {};
    return id;
}

Json service(const std::wstring& base, const std::string& token, const std::string& op, const Json& params,
             const Transport& transport) {
    const auto& protocol = ml::maomaoyunProtocol::spec();
    const auto route = std::find_if(protocol.routes.begin(), protocol.routes.end(),
                                    [&op](const auto& r) { return r.id == op; });
    if (route == protocol.routes.end())
        throw std::runtime_error("不支持的账号操作。");
    auto url = parseUrl(base, true);
    url.path += protocol.pathPrefix + widen(std::string(route->path));
    auto req = getRequest();
    ClearText wipe{req.body};
    if (route->post) {
        req.method = L"POST";
        req.headers += L"Content-Type: application/x-www-form-urlencoded; charset=UTF-8\r\n";
        appendFields(req.body, route->form, token, params);
    }
    if (*route->query) {
        std::string query;
        ClearText wipeQuery{query};
        appendFields(query, route->query, token, params);
        url.path += L"?" + widen(query);
    }
    if (op != "discovery")
        req.headers += L"X-App-Version: " + widen(protocol.version) + L"\r\n";
    if (op == "profile")
        req.headers += protocol.profileHeader;
    const int timeout = op == "discovery" ? 4200 : 12500;
    auto reply = parse(download(url, req, transport, timeout));
    if (checkTransaction(op, reply, params))
        return reply;
    const auto status = reply.find("status");
    const bool strict = op == "login" || op == "sync" || op == "profile";
    if ((status != reply.end() && !status->is_null() &&
         (*status == false || *status == 0 || *status == "0" ||
          (strict && *status != true && *status != 1 && *status != "1" && *status != "success" &&
           *status != 200))) ||
        (reply.contains("success") && reply.at("success") == false) || truthy(reply, "error")) {
        throw std::runtime_error(op == "login" ? "登录失败，请核对服务地址、邮箱及密码。"
                                               : "服务未接受请求，请检查账号状态和操作参数。");
    }
    checkAction(op, reply);
    return reply;
}

std::wstring discover(const Transport& transport) {
    std::set<std::wstring> seen;
    for (const auto source : ml::maomaoyunProtocol::spec().sources) {
        try {
            auto url = parseUrl(source, false);
            url.path += L"?time=" + widen(timestamp());
            auto req = getRequest();
            const auto response = parse(download(url, req, transport, 5400));
            const auto& data = response.contains("url") ? response : response.at("data");
            const auto& urls = data.at("url");
            if (!urls.is_array())
                continue;
            for (size_t i = 0; i < urls.size() && i < 8 && seen.size() < 10; ++i) {
                try {
                    if (!urls[i].is_string())
                        continue;
                    const auto& value = urls[i].get_ref<const std::string&>();
                    if (value.size() > 2048)
                        continue;
                    const auto base = parseUrl(widen(value), true).base();
                    if (!seen.emplace(base).second)
                        continue;
                    if (truthy(service(base, {}, "discovery", {}, transport), "data"))
                        return base;
                } catch (const std::exception&) { /* Try another candidate without credentials. */
                }
            }
        } catch (const std::exception&) { /* Try the next discovery service. */
        }
    }
    throw std::runtime_error("未发现可用服务，请检查网络或手动填写 HTTPS 地址。");
}

namespace detail {
// A subscription returned by the account service is trusted only on the same HTTPS
// origin. Manually entered subscriptions have no account origin or account headers.
Result fetch(const std::wstring& base, const std::wstring& url, const Transport& transport) {
    const auto target = parseUrl(url, false);
    if (!base.empty()) {
        const auto origin = parseUrl(base, true);
        if (origin.host != target.host || origin.port != target.port || target.path == L"/" ||
            target.path.starts_with(L"/?"))
            throw std::runtime_error("账号只能自动读取同源的 HTTPS 订阅。");
    }
    Request req;
    req.headers = L"Accept: */*\r\n";
    auto counters = Json::object();
    auto result = importText(download(target, req, transport, 15000, base.empty() ? &counters : nullptr));
    result.subscriptionUsage = std::move(counters);
    result.source = "subscription";
    return result;
}
} // namespace detail

Result subscribe(const std::wstring& httpsUrl, const Transport& transport) {
    return detail::fetch({}, httpsUrl, transport);
}
} // namespace account
