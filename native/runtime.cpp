#include "runtime.hpp"
#include <winsock2.h>
#include <ws2tcpip.h>
#include <QRegularExpression>
#include <QUrl>
#include <array>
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
    // Ignore the legacy singBox selector. The next save only writes network settings.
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
} // namespace ml
