#include "box_import.hpp"
#include "routing.hpp"
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#endif
#include <algorithm>
#include <charconv>
#include <map>
#include <string_view>
#include <vector>

namespace ml {
namespace {
using mx::Json;
using std::string;
using std::string_view;

bool label(const string& s, size_t limit) {
    return !s.empty() && s.size() <= limit && s.front() != ' ' && s.back() != ' ' &&
           std::none_of(s.begin(), s.end(), [](unsigned char c) { return c < 32 || c == 127; });
}

int number(string_view s, int max) {
    int value = 0;
    const auto [end, err] = std::from_chars(s.data(), s.data() + s.size(), value);
    return err == std::errc{} && end == s.data() + s.size() && value >= 0 && value <= max ? value : -1;
}

void copyField(Json& node, const Json& in, const char* from, const char* to) {
    if (in.contains(from))
        node[to] = in.at(from);
}

// Import data, never an executable configuration. The client owns all listeners,
// controller settings, DNS servers and file paths. A projection must be complete
// for the outbound graph and every traffic rule or the whole import is rejected.
class Projection {
    string location;
    std::map<string, string> tags;
    Json proxies = Json::array(), groups = Json::array(), rules = Json::array();
    size_t ruleBytes = 0;

    [[noreturn]] void fail(const string& reason) const { throw BoxImportError(location + reason + "。"); }
    void only(const Json& obj, std::initializer_list<string_view> fields, const char* reason) const {
        if (!obj.is_object())
            fail("字段应为对象");
        for (auto it = obj.begin(); it != obj.end(); ++it)
            if (std::find(fields.begin(), fields.end(), string_view(it.key())) == fields.end())
                fail(reason);
    }

    int seconds(const Json& duration) const {
        const auto& s = duration.get_ref<const string&>();
        if (s.size() < 2)
            fail("会话时长应为非负整数秒、分钟或小时");
        int factor = s.back() == 's' ? 1 : s.back() == 'm' ? 60 : s.back() == 'h' ? 3600 : 0;
        int n = factor ? number(string_view(s).substr(0, s.size() - 1), 99999999 / factor) : -1;
        if (n < 0)
            fail("会话时长应为非负整数秒、分钟或小时");
        return n * factor;
    }

    void readTls(Json& p, const Json& o, const string& type) const {
        const bool required = type == "trojan" || type == "hysteria2" || type == "tuic" || type == "anytls";
        if (!o.contains("tls")) {
            if (required)
                fail("该协议必须开启 TLS");
            return;
        }
        const auto& tls = o.at("tls");
        only(tls, {"enabled", "server_name", "insecure", "alpn", "utls"}, "TLS 含不支持的字段");
        if (!tls.value("enabled", false)) {
            if (required || tls.size() > tls.count("enabled"))
                fail("TLS 未启用或参数不一致");
            return;
        }
        if (type == "ss" || type == "socks5")
            fail("此协议不支持 TLS 转换");
        if (!required)
            p["tls"] = true;
        copyField(p, tls, "server_name", type == "vmess" || type == "vless" ? "servername" : "sni");
        copyField(p, tls, "insecure", "skip-cert-verify");
        if (tls.contains("alpn")) {
            const auto& alpn = tls.at("alpn");
            p["alpn"] = alpn.is_string() ? Json::array({alpn}) : alpn;
        }
        if (tls.contains("utls")) {
            const auto& u = tls.at("utls");
            only(u, {"enabled", "fingerprint"}, "uTLS 含不支持的字段");
            if (u.value("enabled", false))
                p["client-fingerprint"] = u.at("fingerprint");
            else if (u.contains("fingerprint"))
                fail("uTLS 未启用");
        }
    }

    void readTransport(Json& p, const Json& transport) const {
        const string net = transport.at("type");
        p["network"] = net;
        if (net == "ws") {
            only(transport, {"type", "path", "headers"}, "WebSocket 含不支持的字段");
            Json opts = Json::object();
            copyField(opts, transport, "path", "path");
            copyField(opts, transport, "headers", "headers");
            if (opts.contains("headers") && opts.at("headers").is_object())
                for (auto& header : opts.at("headers"))
                    if (header.is_array() && header.size() == 1) {
                        const Json value = header.front();
                        header = value;
                    }
            p["ws-opts"] = std::move(opts);
        } else if (net == "grpc") {
            only(transport, {"type", "service_name"}, "gRPC 含不支持的字段");
            p["grpc-opts"] = {{"grpc-service-name", transport.value("service_name", "")}};
        } else
            fail("仅支持 WebSocket 或 gRPC 传输");
    }

    Json leaf(const Json& o, const string& tag, string type) const {
        only(o,
             {"type",
              "tag",
              "server",
              "server_port",
              "username",
              "password",
              "uuid",
              "flow",
              "tcp_fast_open",
              "tcp_multi_path",
              "network",
              "tls",
              "transport",
              "version",
              "method",
              "security",
              "alter_id",
              "min_idle_session",
              "idle_session_timeout",
              "idle_session_check_interval",
              "obfs",
              "congestion_control",
              "udp_relay_mode"},
             "含无法转换的出站参数");
        if (type == "shadowsocks")
            type = "ss";
        else if (type == "socks")
            type = "socks5";
        else if (type != "anytls" && type != "hysteria2" && type != "trojan" && type != "tuic" &&
                 type != "vmess" && type != "vless" && type != "http")
            fail("出站协议暂不支持转换");
        Json p = {{"name", tag}, {"type", type}, {"server", o.at("server")}, {"port", o.at("server_port")}};
        for (auto key : {"username", "password", "uuid", "flow"})
            copyField(p, o, key, key);
        copyField(p, o, "tcp_fast_open", "tfo");
        copyField(p, o, "tcp_multi_path", "mptcp");
        if (o.contains("network") && (o.at("network") != "tcp" || type == "anytls"))
            fail("不支持此网络类型");
        if (type != "http")
            p["udp"] = !o.contains("network");
        if (o.contains("version") && (type != "socks5" || o.at("version") != "5"))
            fail("仅支持 SOCKS 5");
        if ((o.contains("method") && type != "ss") || (o.contains("security") && type != "vmess"))
            fail("加密参数与协议不匹配");
        copyField(p, o, "method", "cipher");
        copyField(p, o, "security", "cipher");
        copyField(p, o, "alter_id", "alterId");
        if (type == "vmess") {
            if (!p.contains("cipher"))
                p["cipher"] = "auto";
            if (!p.contains("alterId"))
                p["alterId"] = 0;
        }
        copyField(p, o, "congestion_control", "congestion-controller");
        copyField(p, o, "udp_relay_mode", "udp-relay-mode");
        copyField(p, o, "min_idle_session", "min-idle-session");
        if (o.contains("idle_session_check_interval"))
            p["idle-session-check-interval"] = seconds(o.at("idle_session_check_interval"));
        if (o.contains("idle_session_timeout"))
            p["idle-session-timeout"] = seconds(o.at("idle_session_timeout"));
        if (o.contains("obfs")) {
            const auto& obfs = o.at("obfs");
            only(obfs, {"type", "password"}, "混淆参数不支持");
            p["obfs"] = obfs.at("type");
            p["obfs-password"] = obfs.at("password");
        }
        if (o.contains("transport"))
            readTransport(p, o.at("transport"));
        readTls(p, o, type);
        if ((type == "hysteria2" || type == "tuic") &&
            (p.contains("tfo") || p.contains("mptcp") || p.contains("client-fingerprint")))
            fail("QUIC 节点含不支持的 TCP 或 uTLS 参数");
        if (!mx::validNode(p))
            fail("节点参数不完整、格式不正确或无法转换");
        return p;
    }

    const string& resolve(const string& ref) const {
        auto it = tags.find(ref);
        if (it == tags.end())
            fail("引用的出站不存在");
        return it->second;
    }

    void selector(const Json& o, const string& tag) {
        only(o, {"type", "tag", "outbounds", "default", "interrupt_exist_connections"}, "手选组含不支持的参数");
        const auto& list = o.at("outbounds");
        if (groups.size() >= 256 || !list.is_array() || list.empty() || list.size() > 8448)
            fail("手选组为空或超过数量限制");
        if (o.value("interrupt_exist_connections", false))
            fail("无法转换切换时中断现有连接的设置");
        const auto chosen = o.value("default", list.front().get<string>());
        if (std::find(list.begin(), list.end(), chosen) == list.end())
            fail("默认出站不在手选组内");
        auto members = Json::array({resolve(chosen)});
        for (const auto& item : list) {
            const string& name = resolve(item.get_ref<const string&>());
            if (name == "REJECT")
                fail("手选组中不能包含阻断出站");
            if (item != chosen)
                members.push_back(name);
        }
        groups.push_back({{"name", tag}, {"type", "select"}, {"proxies", std::move(members)}});
    }

    string readOutbounds(const Json& list) {
        if (!list.is_array() || list.empty() || list.size() > 8450)
            fail("出站列表为空或超过数量限制");
        std::vector<string> labels;
        // Resolve forward references before creating selectors or rule targets.
        for (const auto& o : list) {
            location = "第 " + std::to_string(labels.size() + 1) + " 个出站";
            string tag = o.value("tag", "节点 " + std::to_string(labels.size() + 1));
            const string type = o.at("type");
            const string alias = type == "direct" ? "DIRECT" : type == "block" ? "REJECT" : tag;
            if (!label(tag, 800) || !tags.emplace(tag, alias).second)
                fail("标签无效或重复");
            if (type == "direct" || type == "block")
                only(o, {"type", "tag"}, "直连或阻断出站含无法转换的参数");
            else if (type != "selector") {
                if (proxies.size() >= 8192)
                    fail("节点数超过 8192");
                proxies.push_back(leaf(o, tag, type));
            }
            labels.push_back(std::move(tag));
        }
        location.clear();
        if (proxies.empty())
            fail("缺少可用代理节点");
        for (size_t i = 0; i < list.size(); ++i)
            if (list.at(i).at("type") == "selector") {
                location = "第 " + std::to_string(i + 1) + " 个出站";
                selector(list.at(i), labels[i]);
            }
        location.clear();
        return resolve(labels.front());
    }

    string ruleValue(string& kind, const Json& value) const {
        if (kind == "SRC-PORT" || kind == "DST-PORT") {
            if (!value.is_number_integer() || value < 1 || value > 65535)
                fail("端口超出范围");
            return value.dump();
        }
        const auto& text = value.get_ref<const string&>();
        if (!label(text, 4096) || text.find(',') != string::npos)
            fail("匹配值含无法转换的字符或超过长度限制");
        if (kind == "NETWORK") {
            if (text == "tcp")
                return "TCP";
            if (text == "udp")
                return "UDP";
            fail("网络应为 tcp 或 udp");
        }
        if (kind == "IP-CIDR" || kind == "SRC-IP-CIDR") {
            const auto sep = text.find('/');
            const auto ip = text.substr(0, sep);
            in6_addr addr{};
            bool v6 = ip.find(':') != string::npos;
            const int bits = v6 ? 128 : 32;
            if (inet_pton(v6 ? AF_INET6 : AF_INET, ip.c_str(), &addr) != 1 ||
                (sep != string::npos && number(string_view(text).substr(sep + 1), bits) < 0))
                fail("IP 地址或前缀长度无效");
            if (v6 && kind == "IP-CIDR")
                kind = "IP-CIDR6";
            return sep == string::npos ? text + "/" + std::to_string(bits) : text;
        }
        if (kind == "DOMAIN-SUFFIX" && text.front() == '.')
            fail("带前导点的域名后缀无法等价转换");
        return text;
    }

    void appendRule(string entry) {
        ruleBytes += entry.size();
        if (rules.size() >= 100000 || ruleBytes > 12 * 1024 * 1024)
            fail("展开后的规则超过数量或大小限制");
        rules.push_back(std::move(entry));
    }

    void readRule(const Json& rule) {
        static const std::map<string, string> fields{{"domain", "DOMAIN"},
                                                     {"domain_suffix", "DOMAIN-SUFFIX"},
                                                     {"domain_keyword", "DOMAIN-KEYWORD"},
                                                     {"process_name", "PROCESS-NAME"},
                                                     {"process_path", "PROCESS-PATH"},
                                                     {"network", "NETWORK"},
                                                     {"ip_cidr", "IP-CIDR"},
                                                     {"source_ip_cidr", "SRC-IP-CIDR"},
                                                     {"port", "DST-PORT"},
                                                     {"source_port", "SRC-PORT"}};
        if (!rule.is_object() || rule.value("type", "default") != "default" || rule.value("invert", false))
            fail("逻辑或取反条件无法等价转换");
        const string action = rule.value("action", "route");
        string target;
        if (action == "route" && !rule.contains("method"))
            target = resolve(rule.at("outbound").get_ref<const string&>());
        else if (action == "reject" && !rule.contains("outbound") && rule.value("method", "default") == "default")
            target = "REJECT";
        else
            fail("规则动作不支持转换");
        if (target.find(',') != string::npos)
            fail("目标名称不能包含逗号");
        const Json* values = nullptr;
        string type;
        for (const auto& [key, v] : rule.items()) {
            if (key == "type" || key == "invert" || key == "action" || key == "outbound" || key == "method")
                continue;
            auto it = fields.find(key);
            if (it == fields.end())
                fail("含不支持的匹配条件或参数");
            if (values)
                fail("多个匹配条件无法等价转换");
            values = &v;
            type = it->second;
        }
        if (!values || values->empty())
            fail("缺少匹配条件");
        // A list in one field is an OR. Multiple fields have different combining
        // semantics and must never be flattened into separate ordered rules.
        auto emitRule = [&](const Json& value) {
            string kind = type;
            const auto payload = ruleValue(kind, value);
            // A sing-box IP match doesn't trigger DNS resolution on its own.
            const auto suffix = type == "IP-CIDR" ? ",no-resolve" : "";
            appendRule(kind + "," + payload + "," + target + suffix);
        };
        if (values->is_array())
            for (const auto& value : *values)
                emitRule(value);
        else
            emitRule(*values);
    }

    void readRoute(const Json& route, string final) {
        location = "路由配置";
        only(route, {"rules", "final", "default_domain_resolver", "auto_detect_interface"},
             "含无法转换的参数或外部规则集");
        if (route.contains("default_domain_resolver") && !route.at("default_domain_resolver").is_string())
            fail("不支持复杂域名解析器");
        if (route.contains("rules")) {
            const auto& list = route.at("rules");
            if (!list.is_array() || list.size() > 100000)
                fail("规则列表无效或过长");
            size_t index = 0;
            for (const auto& rule : list) {
                location = "第 " + std::to_string(++index) + " 条路由规则";
                readRule(rule);
            }
        }
        location = "默认路由";
        if (route.contains("final"))
            final = resolve(route.at("final").get_ref<const string&>());
        if (groups.empty()) {
            string name = "RULE";
            for (int i = 2; tags.contains(name); ++i)
                name = "RULE-" + std::to_string(i);
            auto members = Json::array();
            for (const auto& node : proxies)
                members.push_back(node.at("name"));
            groups.push_back({{"name", name}, {"type", "select"}, {"proxies", std::move(members)}});
            if (!route.contains("final") && proxies.front().at("name") == final)
                final = name;
        } else {
            auto it = std::find_if(groups.begin(), groups.end(),
                                   [&](const Json& item) { return item.at("name") == final; });
            if (it != groups.end())
                std::rotate(groups.begin(), it, it + 1);
        }
        if (final.find(',') != string::npos)
            fail("目标名称不能包含逗号");
        appendRule("MATCH," + final);
    }

  public:
    Json run(const Json& doc) {
        try {
            only(doc, {"$schema", "outbounds", "inbounds", "log", "experimental", "dns", "route"},
                 "包含无法转换的顶层字段");
            if (doc.contains("dns")) {
                const auto& dns = doc.at("dns");
                if (!dns.is_object() ||
                    (dns.contains("rules") && (!dns.at("rules").is_array() || !dns.at("rules").empty())))
                    fail("无法转换自定义 DNS 规则");
            }
            auto first = readOutbounds(doc.at("outbounds"));
            if (doc.contains("route"))
                readRoute(doc.at("route"), std::move(first));
            else
                readRoute(Json::object(), std::move(first));
            location = "代理组或规则";
            Json overlay = {{"proxy-groups", std::move(groups)}, {"rules", std::move(rules)}};
            Json projected;
            projected["proxies"] = std::move(proxies);
            // Share runtime validation, including group names, cycles and limits.
            routing(projected, overlay);
            return projected;
        } catch (const BoxImportError&) {
            throw;
        } catch (const Json::exception&) {
            fail("字段缺失或类型不正确");
        } catch (const std::runtime_error&) {
            // Never include provider-controlled strings (tags, URLs or credentials).
            fail("包含无效名称、循环引用或无法转换的规则");
        }
    }
};
} // namespace

mx::Json importBox(const mx::Json& document) {
    return Projection{}.run(document);
}
} // namespace ml
