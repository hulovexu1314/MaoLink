#include "runtime.hpp"
#include <winsock2.h>
#include <ws2tcpip.h>
#include <QRegularExpression>
#include <QUrl>
#include <algorithm>
#include <array>
#include <set>
#include <stdexcept>

namespace ml {
namespace {
using Json = nlohmann::json;
using std::string;
bool address(const QString& value) {
    IN_ADDR a{};
    IN6_ADDR b{};
    const auto raw = value.toStdWString();
    return InetPtonW(AF_INET, raw.c_str(), &a) == 1 || InetPtonW(AF_INET6, raw.c_str(), &b) == 1;
}

Json arrayOf(const QStringList& values) {
    Json result = Json::array();
    for (const auto& s : values)
        result.push_back(s.toStdString());
    return result;
}
[[noreturn]] void unsupported(const string& what) {
    throw std::runtime_error("订阅分流不兼容 sing-box（" + what + "），请使用 Mihomo 或确认后切换为单组");
}

Json resolver(QString source, const string& tag, const string& bootstrap) {
    if (source == "system")
        return {{"tag", tag}, {"type", "local"}};
    if (address(source))
        return {{"tag", tag}, {"type", "udp"}, {"server", source.toStdString()}};
    QUrl url(source, QUrl::StrictMode);
    Json item = {{"tag", tag}, {"type", url.scheme().toStdString()}, {"server", url.host().toStdString()}};
    if (!address(url.host()))
        item["domain_resolver"] = bootstrap;
    if (url.port() > 0)
        item["server_port"] = url.port();
    if (url.scheme() == "https")
        item["path"] = url.path(QUrl::FullyEncoded).toStdString();
    return item;
}
} // namespace

QStringList parseResolvers(const QString& addresses) {
    static const QRegularExpression separators("[,，;；\\s]+");
    static const QRegularExpression host(R"(^([A-Za-z0-9](?:[A-Za-z0-9-]{0,61}[A-Za-z0-9])?\.)+[A-Za-z]{2,63}$)");
    static const QRegularExpression path(R"(^/[a-zA-Z0-9._~/-]+$)");
    QStringList result;
    if (addresses.size() > 4096)
        throw std::runtime_error("DNS 列表过长");
    for (const auto& s : addresses.split(separators, Qt::SkipEmptyParts)) {
        if (result.contains(s))
            continue;
        if (result.size() >= 8)
            throw std::runtime_error("每组最多设置 8 个 DNS 服务器");
        if (s.size() > 512 || s.contains(QChar::Null))
            throw std::runtime_error("DNS 地址过长或含无效字符");
        if (s != "system" && !address(s)) {
            QUrl u(s, QUrl::StrictMode);
            if (!u.isValid() || u.host().isEmpty() || u.host().size() > 253 ||
                !(host.match(u.host()).hasMatch() || address(u.host())) || !u.userInfo().isEmpty() ||
                s.contains('@') || s.contains('\\') || u.hasFragment() || u.hasQuery() || u.port(1) <= 0 ||
                !((s.startsWith("https://") && path.match(u.path(QUrl::FullyEncoded)).hasMatch()) ||
                  (s.startsWith("tls://") && u.path().isEmpty())))
                throw std::runtime_error(
                    "DNS 仅支持 IP、system、https://域名/dns-query 或 tls://域名，不能包含凭据或参数");
        }
        result.append(s);
    }
    return result;
}

Json RuntimeOptions::serialize() const {
    return {{"version", 1},
            {"singBox", sing},
            {"ipv6", ipv6},
            {"override", dnsOverride},
            {"allowDirectFallback", allowDirectFallback},
            {"servers", arrayOf(servers)},
            {"nodeServers", arrayOf(nodeServers)},
            {"level", level}};
}
RuntimeOptions RuntimeOptions::from(const Json& doc) {
    RuntimeOptions r;
    if (doc.empty())
        return r;
    if (!doc.is_object() || doc.at("version") != 1)
        throw std::runtime_error("无法读取本机网络设置");
    r.sing = doc.at("singBox").get<bool>();
    r.ipv6 = doc.at("ipv6").get<bool>();
    r.dnsOverride = doc.at("override").get<bool>();
    r.allowDirectFallback = doc.value("allowDirectFallback", false);
    auto read = [&](const char* key) {
        const auto& entries = doc.at(key);
        if (!entries.is_array() || entries.size() > 8)
            throw std::runtime_error("DNS 列表无效");
        QStringList values;
        for (const auto& value : entries)
            values << QString::fromStdString(value.get<string>());
        return parseResolvers(values.join('\n'));
    };
    r.servers = read("servers");
    r.nodeServers = read("nodeServers");
    r.level = doc.at("level").get<int>();
    if (r.level < 0 || r.level > 4)
        throw std::runtime_error("日志级别无效");
    if (r.dnsOverride && r.servers.isEmpty())
        throw std::runtime_error("请先填写常规 DNS 服务器");
    return r;
}

void RuntimeOptions::apply(Json& config) const {
    static constexpr std::array levels{"debug", "info", "warning", "error", "silent"};
    config["log-level"] = levels.at(level);
    config["ipv6"] = ipv6;
    if (!dnsOverride && !config.contains("dns"))
        return;
    auto& dns = config["dns"];
    dns["ipv6"] = ipv6;
    if (!dnsOverride)
        return;
    if (servers.isEmpty() || parseResolvers(servers.join('\n')) != servers ||
        parseResolvers(nodeServers.join('\n')) != nodeServers)
        throw std::runtime_error("请检查 DNS 覆写设置");
    dns["enable"] = true;
    dns["listen"] = "";
    dns["nameserver"] = arrayOf(servers);
    if (!nodeServers.isEmpty()) {
        dns["proxy-server-nameserver"] = arrayOf(nodeServers);
        config.erase("hosts");
    }
    // The OS resolver bootstraps encrypted resolvers with domain names. Do not
    // retain the account's fallback resolvers after an explicit override.
    dns["default-nameserver"] = {"system"};
}

Json makeSingBox(const Json& config, const string& baseBox, const std::vector<string>& groups,
                 const string& active, string& via, const string& landing) {
    if (baseBox.empty())
        throw std::runtime_error("有节点无法完整转换为 sing-box，请使用 Mihomo");
    if (config.contains("sub-rules") || config.contains("rule-providers"))
        unsupported("子规则或规则集");
    auto box = Json::parse(baseBox);
    box.at("inbounds").at(0)["listen_port"] = config.at("mixed-port");
    const auto level = config.at("log-level").get<string>();
    box["log"] = {{"disabled", level == "silent"},
                  {"level", level == "warning"  ? "warn"
                            : level == "silent" ? "error"
                                                : level}};
    box["experimental"] = {{"clash_api",
                            {{"external_controller", config.at("external-controller")},
                             {"secret", config.at("secret")},
                             {"default_mode", config.at("mode")}}}};
    const auto dns = config.value("dns", Json::object());
    const auto resolvers = dns.value("nameserver", Json::array({"system"}));
    const auto nodes = dns.value("proxy-server-nameserver", Json::array());
    if (nodes.size() > 1 || resolvers.size() > 1)
        throw std::runtime_error("sing-box 每栏仅支持一个 DNS 地址，请指定单个节点 DNS 或使用 Mihomo");
    Json servers = Json::array({{{"tag", "bootstrap"}, {"type", "local"}}});
    servers.push_back(resolver(QString::fromStdString(resolvers.at(0).get<string>()), "main", "bootstrap"));
    if (!nodes.empty()) {
        auto ns = resolver(QString::fromStdString(nodes.at(0).get<string>()), "node", "bootstrap");
        if (config.contains("hosts") && ns.contains("server")) {
            const auto name = ns.at("server").get<string>();
            if (config.at("hosts").contains(name)) {
                const auto& hint = config.at("hosts").at(name);
                if (hint.is_array() && hint.size() != 1)
                    throw std::runtime_error("账号 DNS 有多个备用地址，请指定单个节点 DNS 或使用 Mihomo");
                ns["server"] = hint.is_array() ? hint.at(0) : hint;
                ns["tls"] = {{"enabled", true}, {"server_name", name}};
                ns.erase("domain_resolver");
            }
        }
        servers.push_back(ns);
    }
    box["dns"] = {{"servers", std::move(servers)},
                  {"final", "main"},
                  {"strategy", config.at("ipv6") == true ? "prefer_ipv4" : "ipv4_only"}};
    auto& out = box.at("outbounds");
    out.erase(0); // Replace the standalone export selector with the expanded subscription.
    std::set<string> names;
    for (const auto& proxy : out) {
        const auto tag = proxy.at("tag").get<string>();
        if (tag == "DIRECT" || tag == "GLOBAL" || tag == "REJECT")
            unsupported("节点名与保留名称冲突");
        names.insert(tag);
    }
    for (const auto& g : config.at("proxy-groups")) {
        if (g.at("type") != "select" || g.value("disable-udp", false))
            unsupported("自动组、负载均衡或禁用 UDP 的组");
        names.insert(g.at("name").get<string>());
        for (const auto& member : g.at("proxies"))
            if (member == "REJECT" || member == "REJECT-DROP" || member == "COMPATIBLE" || member == "PASS")
                unsupported("特殊组成员");
        out.push_back({{"type", "selector"}, {"tag", g.at("name")}, {"outbounds", g.at("proxies")}});
    }
    if (!landing.empty()) {
        const auto& l = config.at("proxies").back();
        Json item = {{"type", "socks"}, {"version", "5"},           {"tag", landing},
                     {"detour", via},   {"server", l.at("server")}, {"server_port", l.at("port")}};
        for (const auto* field : {"username", "password"})
            if (l.contains(field))
                item[field] = l.at(field);
        out.push_back(std::move(item));
    }
    if (via.empty()) {
        via = "MaoLink-路由";
        while (names.contains(via))
            via += '_';
        out.push_back({{"type", "selector"}, {"tag", via}, {"outbounds", groups}, {"default", active}});
    }
    out.push_back({{"type", "direct"}, {"tag", "DIRECT"}});
    if (!nodes.empty())
        for (auto& proxy : out)
            if (proxy.contains("server") && !proxy.contains("detour"))
                proxy["domain_resolver"] = "node";
    const auto global = landing.empty() ? via : landing;
    Json rules = Json::array({{{"clash_mode", "direct"}, {"action", "route"}, {"outbound", "DIRECT"}},
                              {{"clash_mode", "global"}, {"action", "route"}, {"outbound", global}}});
    bool resolving = false;
    for (const auto& raw : config.at("rules")) {
        auto fields = QString::fromStdString(raw.get<string>()).split(',');
        const auto type = fields.takeFirst();
        const bool final = type == "MATCH";
        bool src = false, noResolve = false;
        while (fields.size() > (final ? 1 : 2)) {
            if (fields.last() == "src")
                src = true;
            else if (fields.last() == "no-resolve")
                noResolve = true;
            else
                unsupported("规则参数");
            fields.removeLast();
        }
        if (fields.size() != (final ? 1 : 2))
            unsupported("规则格式");
        const bool cidr = type == "IP-CIDR" || type == "IP-CIDR6" || type == "SRC-IP-CIDR";
        if ((src || noResolve) && !cidr)
            unsupported("仅在 IP 规则中支持 src 和 no-resolve");
        // sing-box tests destination CIDRs against existing IPs. Resolve only once we
        // reach the first rule that explicitly permits resolving the destination.
        if (cidr && !noResolve && !src && type != "SRC-IP-CIDR" && !resolving) {
            rules.push_back({{"network", {"tcp", "udp"}}, {"action", "resolve"}, {"server", "main"}});
            resolving = true;
        }
        const auto target = fields.takeLast().toStdString();
        Json rule;
        if (target == "REJECT")
            rule = {{"action", "reject"}};
        else if (target == "PASS" || target == "REJECT-DROP" || target == "PASS-RULE" || target == "COMPATIBLE")
            unsupported("规则目标");
        else
            rule = {{"action", "route"}, {"outbound", target == "GLOBAL" ? global : target}};
        if (final) {
            rule["network"] = {"tcp", "udp"};
        } else {
            auto value = fields.first().toStdString();
            if (type == "DOMAIN")
                rule["domain"] = value;
            else if (type == "DOMAIN-SUFFIX")
                rule["domain_suffix"] = value;
            else if (type == "DOMAIN-KEYWORD")
                rule["domain_keyword"] = value;
            else if (type == "PROCESS-NAME")
                rule["process_name"] = value;
            else if (type == "PROCESS-PATH")
                rule["process_path"] = value;
            else if (cidr)
                rule[src || type == "SRC-IP-CIDR" ? "source_ip_cidr" : "ip_cidr"] = value;
            else if (type == "NETWORK")
                rule["network"] = fields.first().toLower().toStdString();
            else if (type == "DST-PORT" || type == "SRC-PORT") {
                bool ok = false;
                const auto port = fields.first().toInt(&ok);
                if (!ok || port < 1 || port > 65535)
                    unsupported("端口范围");
                rule[type == "SRC-PORT" ? "source_port" : "port"] = port;
            } else
                unsupported("当前规则类型");
        }
        rules.push_back(std::move(rule));
    }
    box["route"] = {{"rules", std::move(rules)}, {"final", "DIRECT"}, {"default_domain_resolver", "main"}};
    return box;
}
} // namespace ml
