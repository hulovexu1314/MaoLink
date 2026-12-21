// Standard YAML, JSON, URI and Base64 support adapted from native-export/parser.cpp.
#include "account_detail.hpp"
#include "box_import.hpp"
#include "node_dns.hpp"
#include <QByteArray>
#include <QByteArrayView>
#include <yaml-cpp/yaml.h>
#include <algorithm>
#include <array>
#include <charconv>
#include <cctype>
#include <map>
#include <set>
#include <sstream>
#include <string_view>
namespace mx {
using std::string;
using std::wstring;
constexpr size_t maxBytes = 12 * 1024 * 1024;
#ifdef _WIN32
wstring widen(const string& in) {
    if (in.empty())
        return {};
    if (in.size() > maxBytes * 2)
        throw std::runtime_error("文本过长。");
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, in.data(), int(in.size()), nullptr, 0);
    if (!n)
        throw std::runtime_error("文本并非有效的 UTF-8。");
    wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, in.data(), int(in.size()), w.data(), n);
    return w;
}
string narrow(const wstring& in) {
    if (in.empty())
        return {};
    if (in.size() > maxBytes)
        throw std::runtime_error("文本过长。");
    int n = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, in.data(), int(in.size()), nullptr, 0, nullptr,
                                nullptr);
    if (!n)
        throw std::runtime_error("无法转换文本编码。");
    string out(n, 0);
    WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, in.data(), int(in.size()), out.data(), n, nullptr, nullptr);
    return out;
}
#endif
string base64Encode(const string& bytes) {
    if (bytes.empty() || bytes.size() > maxBytes * 2)
        return {};
    return QByteArray::fromRawData(bytes.data(), qsizetype(bytes.size())).toBase64().toStdString();
}
string base64Raw(const string& input) {
    if (input.empty() || input.size() > maxBytes)
        return {};
    string s;
    s.reserve(input.size());
    bool pad = false;
    for (unsigned char c : input) {
        if (isspace(c))
            continue;
        if (c == '=')
            pad = true;
        else if (pad || !(isalnum(c) || c == '+' || c == '/' || c == '-' || c == '_'))
            return {};
        s += c == '-' ? '+' : c == '_' ? '/' : char(c);
    }
    if (s.empty() || s.size() % 4 == 1)
        return {};
    while (s.size() % 4)
        s += '=';
    auto result = QByteArray::fromBase64Encoding(QByteArray::fromStdString(s),
                                                 QByteArray::AbortOnBase64DecodingErrors);
    return result ? result.decoded.toStdString() : string{};
}
string base64Text(const string& input) {
    auto out = base64Raw(input);
    if (out.empty())
        return {};
    if (out.find('\0') != string::npos || !QByteArrayView(out).isValidUtf8())
        return {};
    return out;
}
namespace {
string trim(const string& s) {
    auto a = s.find_first_not_of(" \t\r\n");
    return a == string::npos ? "" : s.substr(a, s.find_last_not_of(" \t\r\n") - a + 1);
}
string lower(string s) {
    for (auto& c : s)
        if (c >= 'A' && c <= 'Z')
            c += 32;
    return s;
}
int number(const string& value) {
    int n = -1;
    const auto end = value.data() + value.size();
    auto [p, error] = std::from_chars(value.data(), end, n);
    return error == std::errc{} && p == end ? n : -1;
}
string str(const Json& obj, std::initializer_list<const char*> keys) {
    for (auto key : keys)
        if (obj.contains(key)) {
            const auto& item = obj[key];
            if (item.is_string() && !item.get_ref<const string&>().empty())
                return item.get<string>();
            if (item.is_number_integer())
                return item.dump();
        }
    return {};
}
string unescape(const string& text) {
    string out;
    for (size_t i = 0; i < text.size(); i++) {
        if (text[i] != '%') {
            out += text[i];
            continue;
        }
        if (i + 2 >= text.size())
            throw std::runtime_error("节点链接转义错误。");
        int c = 0;
        const char* begin = text.data() + i + 1;
        auto [p, e] = std::from_chars(begin, begin + 2, c, 16);
        if (e != std::errc{} || p != begin + 2 || c <= 0 || c > 255)
            throw std::runtime_error("节点链接转义错误。");
        out += char(c);
        i += 2;
    }
    return out;
}
// Normalize the transport shared by the v2rayN VMess JSON and standard URI
// queries. Each field must be consumed. Never downgrade an unknown transport
// (for example REALITY or HTTP Upgrade) to plain TCP or generic WebSocket.
bool linkOptions(Json& node, Json fields, bool vmessJson) {
    const auto type = node.at("type").get<string>();
    const bool vm = type == "vmess" || type == "vless";
    const bool stream = vm || type == "trojan";
    auto take = [&](std::initializer_list<const char*> keys) {
        string value;
        for (auto key : keys) {
            auto it = fields.find(key);
            if (it == fields.end())
                continue;
            if (!it->is_string() && !it->is_number_integer() && !it->is_boolean())
                throw std::runtime_error("节点链接字段格式无效。");
            auto current = it->is_string() ? it->get<string>() : it->dump();
            if (!value.empty() && !current.empty() && current != value)
                throw std::runtime_error("节点链接参数冲突。");
            if (!current.empty())
                value = std::move(current);
            fields.erase(it);
        }
        return value;
    };
    auto copy = [&](const char* name, std::initializer_list<const char*> keys) {
        auto value = take(keys);
        if (!value.empty())
            node[name] = std::move(value);
    };
    if (vmessJson) {
        const auto version = take({"v"});
        if (!version.empty() && version != "2")
            return false;
        auto ps = take({"ps"});
        if (!node.contains("name") && !ps.empty())
            node["name"] = std::move(ps);
        node["uuid"] = take({"id"});
        node["server"] = take({"add"});
        node["port"] = number(take({"port"}));
        // In the JSON share format, type is TCP header obfuscation, not net.
        const auto header = take({"type"});
        if (!header.empty() && header != "none")
            return false;
    }
    if (type == "vmess") {
        copy("alterId", {"aid", "alterId"});
        copy("cipher", {"scy", "cipher"});
    }
    if (type == "vless") {
        const auto encryption = take({"encryption"});
        if (!encryption.empty() && encryption != "none")
            return false;
        copy("flow", {"flow"});
    }
    if (type == "tuic") {
        copy("congestion-controller", {"congestion_control", "congestion-controller"});
        copy("udp-relay-mode", {"udp_relay_mode", "udp-relay-mode"});
    }
    if (type == "hysteria2") {
        copy("obfs", {"obfs"});
        copy("obfs-password", {"obfs-password"});
    }
    if (type == "anytls") {
        copy("idle-session-check-interval",
             {"idle-session-check-interval", "idleSessionCheckInterval", "idle_session_check_interval"});
        copy("idle-session-timeout", {"idle-session-timeout", "idleSessionTimeout", "idle_session_timeout"});
        copy("min-idle-session", {"min-idle-session", "minIdleSession", "min_idle_session"});
    }
    if (type != "ss") {
        auto security = lower(take({"security", "tls"}));
        if (security == "tls" || security == "true" || security == "1") {
            if (vm)
                node["tls"] = true;
        } else if (!security.empty() && (!vm || (security != "none" && security != "false" && security != "0"))) {
            return false;
        }
        copy("sni", {"sni", "peer", "servername", "serverName", "server_name"});
        copy("client-fingerprint", {"fp", "client-fingerprint", "clientFingerprint", "client_fingerprint"});
        copy("skip-cert-verify", {"insecure", "allowInsecure", "allow_insecure", "skip-cert-verify",
                                  "skipCertVerify", "skip_cert_verify"});
        copy("alpn", {"alpn"});
    }
    copy("udp", {"udp"});
    copy("tfo", {"tfo"});
    copy("mptcp", {"mptcp"});
    if ((vm || type == "tuic" || type == "trojan") && !node.contains("udp"))
        node["udp"] = true;
    const auto net = lower(take({"net", "type", "network"}));
    if (stream) {
        const auto header = take({"headerType"});
        if (!header.empty() && header != "none")
            return false;
        const auto host = take({"host"});
        const auto path = take({"path"});
        if (net == "ws") {
            node["network"] = "ws";
            node["ws-opts"] = {{"path", path.empty() ? "/" : path}};
            if (!host.empty())
                node["ws-opts"]["headers"] = {{"Host", host}};
        } else if (net == "grpc") {
            const auto service = take({"serviceName", "grpc-service-name"});
            const auto mode = take({"mode"});
            if (!host.empty() || (!mode.empty() && mode != "gun") ||
                (!service.empty() && !path.empty() && path != service))
                return false;
            node["network"] = "grpc";
            node["grpc-opts"] = {{"grpc-service-name", service.empty() ? path : service}};
        } else if ((!net.empty() && net != "tcp") || !host.empty() || !path.empty()) {
            return false;
        }
    } else if (!net.empty() && !(type == "anytls" && net == "tcp")) {
        return false;
    }
    return fields.empty();
}

Json link(string s) {
    const auto sep = s.find("://");
    if (sep == string::npos || s.size() > 65536)
        return nullptr;
    auto type = lower(s.substr(0, sep));
    if (type == "hy2")
        type = "hysteria2";
    if (type != "anytls" && type != "ss" && type != "hysteria2" && type != "trojan" && type != "vless" &&
        type != "vmess" && type != "tuic")
        return nullptr;
    s.erase(0, sep + 3);
    Json result = {{"type", type}};
    auto pos = s.find('#');
    if (pos != string::npos) {
        result["name"] = unescape(s.substr(pos + 1));
        s.resize(pos);
    }
    if (type == "vmess" && s.find('@') == string::npos) {
        auto payload = base64Text(unescape(s));
        const auto decoded = Json::parse(
            payload,
            [](int depth, Json::parse_event_t, Json&) {
                if (depth > 4)
                    throw std::runtime_error("节点链接层次过深。");
                return true;
            },
            false);
        if (!decoded.is_object() || !linkOptions(result, decoded, true))
            return nullptr;
        return result;
    }
    Json params = Json::object();
    pos = s.find('?');
    if (pos != string::npos) {
        std::istringstream q(s.substr(pos + 1));
        s.resize(pos);
        string kv;
        while (std::getline(q, kv, '&')) {
            if (kv.empty())
                continue;
            auto i = kv.find('=');
            if (i == string::npos)
                return nullptr;
            std::replace(kv.begin(), kv.end(), '+', ' ');
            auto key = unescape(kv.substr(0, i));
            if (key.empty() || params.contains(key))
                return nullptr;
            params[key] = unescape(kv.substr(i + 1));
        }
    }
    if (type == "ss" && s.find('@') == string::npos)
        s = base64Text(unescape(s));
    if (!s.empty() && s.back() == '/')
        s.pop_back();
    const auto at = s.rfind('@');
    if (at == string::npos || !at || at + 1 >= s.size())
        return nullptr;
    auto server = s.substr(at + 1);
    auto port = 443;
    const auto colon = server.rfind(':');
    if (colon != string::npos && server.back() != ']') {
        port = number(server.substr(colon + 1));
        server.resize(colon);
    } else if (type == "ss")
        return nullptr;
    if (server.empty() || (server.find(':') != string::npos && (server.front() != '[' || server.back() != ']')))
        return nullptr;
    result["server"] = server;
    result["port"] = port;
    auto auth = unescape(s.substr(0, at));
    if (type == "ss") {
        if (auth.find(':') == string::npos)
            auth = base64Text(auth);
        const auto delim = auth.find(':');
        if (!delim || delim == string::npos)
            return nullptr;
        result["cipher"] = auth.substr(0, delim);
        auth.erase(0, delim + 1);
    }
    if (type == "vless" || type == "vmess") {
        result["uuid"] = auth;
    } else if (type == "tuic") {
        const auto delim = auth.find(':');
        if (delim == string::npos || !delim || delim + 1 == auth.size())
            return nullptr;
        result["uuid"] = auth.substr(0, delim);
        result["password"] = auth.substr(delim + 1);
    } else
        result["password"] = auth;
    if (!linkOptions(result, std::move(params), false))
        return nullptr;
    return result;
}
Json yamlValue(const YAML::Node& n, int depth, int& remaining, size_t& budget) {
    if (depth > 18 || --remaining < 0)
        throw std::runtime_error("配置层次或长度超限。");
    if (n.IsNull())
        return nullptr;
    if (n.IsScalar()) {
        auto v = n.Scalar();
        if (v.size() > 65536 || v.size() > budget)
            throw std::runtime_error("配置展开后过长。");
        budget -= v.size();
        if (n.Tag() == "?") {
            if (lower(v) == "true")
                return true;
            if (lower(v) == "false")
                return false;
        }
        return v;
    }
    if (n.IsSequence()) {
        Json list = Json::array();
        for (const auto& child : n)
            list.push_back(yamlValue(child, depth + 1, remaining, budget));
        return list;
    }
    Json out = Json::object();
    if (!n.IsMap())
        return out;
    Json defaults;
    for (const auto& e : n) {
        if (!e.first.IsScalar())
            throw std::runtime_error("配置字段无效。");
        const auto& key = e.first.Scalar();
        if (key.size() > 256 || key.size() > budget)
            throw std::runtime_error("配置字段过长。");
        budget -= key.size();
        // yaml-cpp resolves aliases, but leaves merge keys to the caller. Expand
        // each use within the same depth, element and byte budgets as literal data.
        if (key == "<<" && (e.first.Tag() == "?" || e.first.Tag() == "tag:yaml.org,2002:merge")) {
            if (!defaults.is_null())
                throw std::runtime_error("配置中存在重复的合并键。");
            defaults = yamlValue(e.second, depth + 1, remaining, budget);
            if (!defaults.is_object() && !defaults.is_array())
                throw std::runtime_error("配置合并项必须是映射或映射列表。");
        } else {
            if (out.contains(key))
                throw std::runtime_error("配置字段重复。");
            out[key] = yamlValue(e.second, depth + 1, remaining, budget);
        }
    }
    // Explicit entries take precedence regardless of position. For a sequence of
    // defaults the first mapping wins, as required by YAML merge semantics.
    auto merge = [&](Json& values) {
        if (!values.is_object())
            throw std::runtime_error("配置合并列表只能包含映射。");
        for (auto& [key, value] : values.items())
            if (!out.contains(key))
                out[key] = std::move(value);
    };
    if (defaults.is_array()) {
        for (auto& item : defaults)
            merge(item);
    } else if (defaults.is_object())
        merge(defaults);
    return out;
}
Json readText(string s, bool base, bool& opaque) {
    if (s.size() > maxBytes)
        return nullptr;
    if (s.starts_with("\xef\xbb\xbf"))
        s.erase(0, 3);
    s = trim(s);
    if (s.empty() || s.front() == '<')
        return nullptr;
    if (s.starts_with("mm2.")) {
        opaque = true;
        return nullptr;
    }
    if (s.front() == '{' || s.front() == '[' || s.starts_with("//") || s.starts_with("/*")) {
        // JSON normally keeps the last duplicate key. Reject ambiguous sing-box
        // files so a later "rules" or "outbounds" cannot hide an earlier list.
        std::array<size_t, 41> keys{};
        bool duplicate = false, box = false;
        auto doc = Json::parse(
            s,
            [&](int d, Json::parse_event_t event, const Json& value) {
                if (d > 40)
                    throw std::runtime_error("配置嵌套过深。");
                if (event == Json::parse_event_t::object_start)
                    keys[d] = 0;
                else if (event == Json::parse_event_t::key) {
                    ++keys[d - 1];
                    if (d == 1 && value == "outbounds")
                        box = true;
                } else if (event == Json::parse_event_t::object_end && keys[d] != value.size())
                    duplicate = true;
                return true;
            },
            false, true);
        if (box && (doc.is_discarded() || duplicate))
            throw ml::BoxImportError(duplicate ? "JSON 对象含重复字段。" : "JSON 格式无效或内容不完整。");
        if (!doc.is_discarded())
            return doc;
    }
    // YAML mapping keys may be quoted and allow whitespace before the colon.
    // URI lists and base64 subscriptions still go through their own parsers.
    auto hasMapping = [&](std::string_view key) {
        for (size_t pos = s.find(key); pos != string::npos; pos = s.find(key, pos + key.size())) {
            auto end = pos + key.size();
            if (pos && (s[pos - 1] == '"' || s[pos - 1] == '\'') && end < s.size() && s[end] == s[pos - 1])
                ++end;
            end = s.find_first_not_of(" \t", end);
            if (end != string::npos && s[end] == ':')
                return true;
        }
        return false;
    };
    if (s.starts_with("- ") || hasMapping("proxies") || hasMapping("nodes") || hasMapping("proxy-providers") ||
        hasMapping("configsNodes")) {
        int remaining = 120000;
        size_t budget = maxBytes;
        auto docs = YAML::LoadAll(s);
        if (docs.size() != 1)
            return nullptr;
        return yamlValue(docs.front(), 0, remaining, budget);
    }
    if (s.find("://") != string::npos) {
        Json list = Json::array();
        std::istringstream lines(s);
        string line;
        while (std::getline(lines, line) && list.size() <= 8192) {
            line = trim(line);
            if (!line.empty() && line[0] != '#')
                list.push_back(line);
        }
        return list;
    }
    if (base && s.size() >= 12) {
        auto plain = base64Text(s);
        if (!plain.empty()) {
            auto item = readText(plain, false, opaque);
            if (!item.is_null())
                return item;
        }
        if (s.size() >= 64)
            opaque = true;
    }
    return nullptr;
}
Json normalize(const Json& src, size_t index) {
    if (!src.is_object())
        return nullptr;
    string type = lower(trim(str(src, {"type", "protocol"})));
    if (type == "shadowsocks")
        type = "ss";
    if (type == "hy2")
        type = "hysteria2";
    if (type == "socks")
        type = "socks5";
    string host = trim(str(src, {"server", "address", "add", "ip", "host"}));
    if (host.size() > 2 && host.front() == '[' && host.back() == ']')
        host = host.substr(1, host.size() - 2);
    const auto port = number(str(src, {"port", "server_port", "serverPort"}));
    if (type.empty() || host.empty() || host.size() > 255 || port < 1 || port > 65535)
        return nullptr;
    auto name = trim(str(src, {"name", "remarks", "remark", "ps", "tag"}));
    if (name.empty())
        name = "节点 " + std::to_string(index + 1);
    Json out = {{"name", name}, {"type", type}, {"server", host}, {"port", port}};
    for (auto k : {"username",
                   "password",
                   "cipher",
                   "uuid",
                   "flow",
                   "network",
                   "tls",
                   "sni",
                   "alpn",
                   "fingerprint",
                   "client-fingerprint",
                   "skip-cert-verify",
                   "udp",
                   "tfo",
                   "mptcp",
                   "obfs",
                   "obfs-password",
                   "alterId",
                   "idle-session-check-interval",
                   "idle-session-timeout",
                   "min-idle-session",
                   "ws-opts",
                   "grpc-opts",
                   "reality-opts",
                   "packet-encoding",
                   "dialer-proxy",
                   "plugin",
                   "plugin-opts",
                   "smux",
                   "http-opts",
                   "h2-opts",
                   "ip-version",
                   "ports",
                   "udp-over-tcp",
                   "up",
                   "down",
                   "congestion-controller",
                   "udp-relay-mode"})
        if (src.contains(k) && !src[k].is_null())
            out[k] = src[k];
    if (type == "ss" && !out.contains("cipher"))
        out["cipher"] = str(src, {"method"});
    if (type == "vmess" || type == "vless") {
        if (!out.contains("uuid"))
            out["uuid"] = str(src, {"id"});
        if (out["uuid"].empty())
            return nullptr;
        if (type == "vmess") {
            if (!out.contains("cipher"))
                out["cipher"] = "auto";
            if (!out.contains("alterId"))
                out["alterId"] = 0;
        }
    }
    if (type == "anytls" || type == "trojan" || type == "ss" || type == "hysteria2")
        if (!out.contains("password") || !out["password"].is_string() || out["password"].empty())
            return nullptr;
    if (type == "ss" && out["cipher"].empty())
        return nullptr;
    if (type == "anytls" && src.contains("tls") && src["tls"].is_object()) {
        const auto& tls = src["tls"];
        out.erase("tls");
        if (tls.contains("enabled") && tls["enabled"] == false)
            return nullptr;
        for (const auto& [key, item] : tls.items()) {
            if (key == "server_name" || key == "sni" || key == "servername" || key == "serverName")
                out["sni"] = item;
            else if (key == "alpn")
                out["alpn"] = item;
            else if (key == "insecure")
                out["skip-cert-verify"] = item;
            else if (key == "utls" && item.is_object() && item.contains("fingerprint") &&
                     item.value("enabled", true))
                out["client-fingerprint"] = item["fingerprint"];
            else if (key != "enabled")
                return nullptr;
        }
    }
    const auto sni = str(src, {"sni", "servername", "server_name", "serverName", "peer"});
    if (!sni.empty()) {
        if (type == "vmess" || type == "vless") {
            out.erase("sni");
            out["servername"] = sni;
        } else
            out["sni"] = sni;
    }
    for (const auto& [from, to] :
         std::map<string, string>{{"insecure", "skip-cert-verify"},
                                  {"skip_cert_verify", "skip-cert-verify"},
                                  {"skipCertVerify", "skip-cert-verify"},
                                  {"allowInsecure", "skip-cert-verify"},
                                  {"allow_insecure", "skip-cert-verify"},
                                  {"client_fingerprint", "client-fingerprint"},
                                  {"clientFingerprint", "client-fingerprint"},
                                  {"fp", "client-fingerprint"},
                                  {"idle_session_check_interval", "idle-session-check-interval"},
                                  {"idle_session_timeout", "idle-session-timeout"},
                                  {"min_idle_session", "min-idle-session"},
                                  {"idleSessionCheckInterval", "idle-session-check-interval"},
                                  {"idleSessionTimeout", "idle-session-timeout"},
                                  {"minIdleSession", "min-idle-session"},
                                  {"congestion_control", "congestion-controller"},
                                  {"udp_relay_mode", "udp-relay-mode"},
                                  {"net", "network"}})
        if (src.contains(from) && !out.contains(to))
            out[to] = src[from];
    for (auto k : {"skip-cert-verify", "udp", "tls", "tfo", "mptcp"})
        if (out.contains(k) && !out[k].is_boolean()) {
            const auto flag = lower(str(out, {k}));
            if (flag == "true" || flag == "1" || (std::string_view(k) == "tls" && flag == "tls"))
                out[k] = true;
            else if (flag == "false" || flag == "0" || (std::string_view(k) == "tls" && flag == "none"))
                out[k] = false;
            else
                return nullptr;
        }
    if (out.contains("alpn") && out["alpn"].is_string()) {
        std::istringstream list(out["alpn"].get<string>());
        string a;
        out["alpn"] = Json::array();
        while (std::getline(list, a, ','))
            if (!trim(a).empty())
                out["alpn"].push_back(trim(a));
    }
    for (auto k : {"idle-session-check-interval", "idle-session-timeout", "min-idle-session", "alterId"})
        if (out.contains(k)) {
            auto v = str(out, {k});
            if (v.ends_with("s") && string(k).starts_with("idle-"))
                v.pop_back();
            const auto n = number(v);
            if (n < 0)
                return nullptr;
            out[k] = n;
        }
    if (type == "anytls" && out.value("network", "") == "tcp")
        out.erase("network");
    if (type == "tuic" && (!out.contains("uuid") || !out.contains("password")))
        return nullptr;
    return out;
}
using account::detail::Parsed;

// Preview labels are presentation data only. A link or opaque value is never a
// candidate for display as a label, and labels are not fed to the profile exporter.
string previewLabel(const Json& entry, bool plainNames) {
    auto name = trim(plainNames && entry.is_string() ? entry.get<string>()
                                                     : str(entry, {"name", "remarks", "remark", "ps", "tag"}));
    if (name.empty() || name.size() > 180 || name.find("://") != string::npos || name.starts_with("mm2."))
        return {};
    for (unsigned char c : name)
        if (c < 32 || c == 127)
            return {};
    if (name.size() >= 32 &&
        name.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_+/=-") ==
            string::npos)
        return {};
    if (!QByteArrayView(name).isValidUtf8())
        return {};
    return name;
}
class Reader {
    int remaining = 100;
    size_t total = 0;
    Parsed found;

    struct Batch {
        Parsed view;
        std::set<string> names;
        std::map<string, int> suffix;
    };

    // An inline payload is data, never a source of URLs or additional providers.
    // Do not silently omit unsupported connection options during normalization.
    static bool providerRecord(const Json& item, const Json& node) {
        if (item.is_string())
            return true; // A standard node URI parsed by link().
        if (!item.is_object())
            return false;
        static const std::set<string> aliases = {"remarks",
                                                 "remark",
                                                 "ps",
                                                 "tag",
                                                 "protocol",
                                                 "address",
                                                 "add",
                                                 "ip",
                                                 "host",
                                                 "server_port",
                                                 "serverPort",
                                                 "method",
                                                 "id",
                                                 "servername",
                                                 "server_name",
                                                 "serverName",
                                                 "sni",
                                                 "peer",
                                                 "insecure",
                                                 "skip_cert_verify",
                                                 "skipCertVerify",
                                                 "allowInsecure",
                                                 "allow_insecure",
                                                 "client_fingerprint",
                                                 "clientFingerprint",
                                                 "fp",
                                                 "idle_session_check_interval",
                                                 "idle_session_timeout",
                                                 "min_idle_session",
                                                 "idleSessionCheckInterval",
                                                 "idleSessionTimeout",
                                                 "minIdleSession",
                                                 "congestion_control",
                                                 "udp_relay_mode",
                                                 "net",
                                                 "network",
                                                 "tls"};
        for (auto it = item.begin(); it != item.end(); ++it)
            if (!node.contains(it.key()) && !aliases.contains(it.key()))
                return false;
        return true;
    }
    static void append(Batch& batch, const Json& items, bool plainNames, bool inlinePayload) {
        auto& [view, names, suffix] = batch;
        view.preview += static_cast<int>(items.size());
        for (const auto& entry : items) {
            try {
                auto preview = previewLabel(entry, plainNames);
                if (!preview.empty())
                    view.previewNames.push_back(std::move(preview));
                Json parsed;
                const Json* record = &entry;
                if (entry.is_string() || entry.contains("uri") || entry.contains("link")) {
                    auto uri = entry.is_string() ? entry.get<string>() : str(entry, {"uri", "link"});
                    if (uri.find("://") != string::npos) {
                        parsed = link(uri);
                        record = &parsed;
                    }
                }
                auto n = normalize(*record, view.proxies.size());
                if (inlinePayload && !providerRecord(entry, n))
                    continue;
                // Match native-export validation per node so a malformed URI or
                // unrepresentable transport cannot disable an entire mixed list.
                if (!n.is_null() && validNode(n)) {
                    string name = n["name"].get<string>();
                    auto label = name;
                    auto& next = suffix[name];
                    if (!next)
                        next = 2;
                    while (!names.insert(label).second)
                        label = name + " (" + std::to_string(next++) + ")";
                    n["name"] = label;
                    view.proxies.push_back(std::move(n));
                }
            } catch (const std::exception&) {
            }
        }
        view.skipped = view.preview - int(view.proxies.size());
    }
    void commit(Parsed view) {
        if (!view.proxies.empty()) {
            // Some API envelopes include both a full profile and a longer flat
            // node preview. Never replace a routed profile with a flat list.
            auto routed = [](const Parsed& p) {
                return p.routing.contains("rules") || p.routing.contains("proxy-groups") ||
                       p.routing.contains("sub-rules");
            };
            if (found.proxies.empty() ||
                (routed(view) != routed(found) ? routed(view) : view.proxies.size() > found.proxies.size())) {
                view.previewNames.clear();
                view.opaque = found.opaque;
                found = std::move(view);
            }
        } else if (found.proxies.empty()) {
            found.preview = std::max(found.preview, view.preview);
            found.skipped = found.preview;
            if (view.previewNames.size() > found.previewNames.size())
                found.previewNames = std::move(view.previewNames);
        }
    }
    // Keep an unmodified copy of the matched subscription sections, never a copy of
    // the account envelope. The engine gets a separate projection and must diagnose
    // malformed sections or references to skipped nodes instead of losing the rules.
    static void subscription(Parsed& view, const Json& document, const char* nodes) {
        view.nodeDns = ml::nodeDns(document);
        for (auto key : {nodes, "proxy-providers", "proxy-groups", "rules", "rule-providers", "sub-rules"})
            if (document.contains(key))
                view.original[key] = document.at(key);
        for (auto key : {"proxy-groups", "rules", "rule-providers", "sub-rules"})
            if (document.contains(key))
                view.routing[key] = document.at(key);
        if (auto it = view.routing.find("proxy-groups"); it != view.routing.end() && it->is_array()) {
            for (auto& group : *it)
                if (group.is_object())
                    for (auto key : {"url", "icon", "header", "headers"})
                        group.erase(key);
        }
    }
    void consider(const Json& items, const Json* parent = nullptr, bool plainNames = false,
                  const char* nodes = "proxies") {
        if (items.empty() || !items.is_array() || items.size() > 8192)
            return;
        Batch batch;
        append(batch, items, plainNames, false);
        if (!batch.view.proxies.empty()) {
            if (parent)
                subscription(batch.view, *parent, nodes);
            else
                batch.view.original["proxies"] = items;
        }
        commit(std::move(batch.view));
    }

    // Expand only validated inline nodes. Resolve group "use" references together
    // with ordinary members in the engine so both use the same filters and errors.
    static bool appendProvider(Batch& batch, const string& name, const Json& provider, Json& lists) {
        if (name.empty() || name.size() > 800 || name.find("://") != string::npos ||
            std::any_of(name.begin(), name.end(), [](unsigned char c) { return c < 32 || c == 127; }) ||
            !provider.is_object() || !provider.contains("type") || provider.at("type") != "inline" ||
            !provider.contains("payload") || !provider.at("payload").is_array())
            return false;
        for (const auto& [key, value] : provider.items())
            if (key != "type" && key != "payload" && key != "health-check" && key != "interval")
                return false;
        const auto& nodes = provider.at("payload");
        if (nodes.size() + batch.view.preview > 8192)
            return false;
        const auto begin = batch.view.proxies.size();
        append(batch, nodes, false, true);
        auto& names = lists[name];
        names = Json::array();
        for (size_t i = begin; i < batch.view.proxies.size(); ++i)
            names.push_back(batch.view.proxies.at(i).at("name"));
        return true;
    }
    void considerProviders(const Json& document) {
        Batch batch;
        string error;
        const char* key = "proxies";
        if (!document.contains(key))
            key = document.contains("nodes") ? "nodes" : "configsNodes";
        if (document.contains(key)) {
            const auto& nodes = document.at(key);
            if (nodes.is_array() && nodes.size() <= 8192)
                append(batch, nodes, false, false);
            else if (!nodes.is_null())
                error = "订阅中的节点必须是列表，且最多包含 8192 个节点。";
        }
        const auto& providers = document.at("proxy-providers");
        auto lists = Json::object();
        if (!providers.is_object() || providers.size() > 256) {
            error = "proxy-providers 必须是对象，且最多包含 256 个提供器。";
        } else {
            size_t pos = 0;
            for (const auto& [name, provider] : providers.items()) {
                ++pos;
                if (!appendProvider(batch, name, provider, lists) && error.empty())
                    error = "第 " + std::to_string(pos) +
                            " 个代理提供器无法加载，仅支持含有效 payload 的 inline 提供器。";
            }
        }
        if (!batch.view.proxies.empty()) {
            subscription(batch.view, document, key);
            if (!lists.empty())
                batch.view.routing["inline-providers"] = std::move(lists);
            if (!error.empty())
                batch.view.routing["routing-error"] = std::move(error);
        }
        commit(std::move(batch.view));
    }
    void visit(const Json& x, int depth, bool root, bool plainNames = false) {
        if (depth > 7 || --remaining < 0)
            return;
        if (x.is_string() && !root) {
            auto& s = x.get_ref<const string&>();
            total += s.size();
            if (total > maxBytes * 3)
                return;
            auto doc = readText(s, true, found.opaque);
            if (!doc.is_null())
                visit(doc, depth + 1, false, plainNames);
        } else if (x.is_array() && !root)
            consider(x, nullptr, plainNames);
        else if (x.is_object()) {
            if (x.contains("outbounds")) {
                const auto projection = ml::importBox(x);
                Parsed view;
                view.proxies = projection.at("proxies");
                view.preview = static_cast<int>(view.proxies.size());
                subscription(view, projection, "proxies");
                commit(std::move(view));
                return;
            }
            if (!root && (x.contains("type") || x.contains("protocol")) &&
                (x.contains("server") || x.contains("address")))
                consider(Json::array({x}));
            const bool provider = x.contains("proxy-providers") && !x["proxy-providers"].empty();
            if (provider) {
                if (found.proxies.empty())
                    found.provider = true;
                considerProviders(x);
            }
            for (auto key : {"profile", "clash100", "proxies", "configsNodes", "nodes", "clash", "config",
                             "configs", "data", "body"}) {
                if (!x.contains(key))
                    continue;
                try {
                    const auto field = std::string_view(key);
                    if (x[key].is_array() && (field == "proxies" || field == "configsNodes" || field == "nodes")) {
                        if (!provider)
                            consider(x[key], &x, field != "proxies", key);
                    } else if (!provider || field != "proxies") {
                        visit(x[key], depth + 1, root && field == "data",
                              field == "configsNodes" || field == "nodes");
                    }
                } catch (const ml::BoxImportError&) {
                    throw;
                } catch (const std::exception&) {
                }
            }
        }
    }

  public:
    Parsed parse(const Json& reply) {
        visit(reply, 0, true);
        return std::move(found);
    }
};
} // namespace
Standard parseStandard(const Json& reply) {
    return Reader{}.parse(reply);
}
} // namespace mx

namespace account::detail {
Parsed inspect(const mx::Json& document) {
    return mx::Reader{}.parse(document);
}
} // namespace account::detail
