#include "policy.hpp"
#include "routing.hpp"
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#endif
#include <QRegularExpression>
#include <QUrl>
#include <algorithm>
#include <set>
#include <stdexcept>

namespace ml {
namespace {
using Json = nlohmann::json;
using std::string;
[[noreturn]] void bad(const string& message) {
    throw std::runtime_error(message);
}
QString field(const Json& value, const char* key) {
    const auto raw = value.value(key, "");
    if (raw.size() > 1024 || raw.find('\0') != string::npos)
        bad("输入文本过长或含有空字符");
    return QString::fromStdString(raw);
}
int ipBits(const QString& s) {
    in_addr ipv4{};
    in6_addr ipv6{};
    auto host = s.toStdString();
    if (inet_pton(AF_INET, host.c_str(), &ipv4) == 1)
        return 32;
    if (inet_pton(AF_INET6, host.c_str(), &ipv6) == 1)
        return 128;
    return 0;
}
QString domain(QString value) {
    if (value.endsWith('.'))
        value.chop(1);
    const auto ascii = QString::fromLatin1(QUrl::toAce(value)).toLower();
    static const QRegularExpression legal(
        R"(^[a-z0-9_](?:[a-z0-9_-]{0,61}[a-z0-9_])?(?:\.[a-z0-9_](?:[a-z0-9_-]{0,61}[a-z0-9_])?)*$)");
    if (ascii.size() > 253 || !legal.match(ascii).hasMatch())
        return {};
    return ascii;
}
bool badText(const QString& s) {
    return s.contains(QRegularExpression("[\\x00-\\x1f\\x7f]"));
}
} // namespace
Json normalizePolicy(const Json& input) {
    try {
        if (!input.is_null() && !input.is_object())
            bad("自定义设置格式错误");
        const Json empty = Json::object();
        const auto& obj = input.is_null() ? empty : input;
        const auto landings = obj.value("landings", Json::array());
        const auto rules = obj.value("rules", Json::array());
        if (!landings.is_array() || landings.size() > 20)
            bad("最多可保存 20 个落地代理");
        if (!rules.is_array() || rules.size() > 200)
            bad("最多可保存 200 条自定义规则");
        const auto enabled = obj.value("rulesEnabled", false);
        const auto landing = obj.value("landingEnabled", false);
        const auto index = obj.value("landingIndex", 0);
        if (landing && landings.empty())
            bad("请先添加落地代理");
        if (!landings.empty() && (index < 0 || size_t(index) >= landings.size()))
            bad("请选择有效的落地代理");
        Json out = {{"rulesEnabled", enabled},
                    {"landingEnabled", landing},
                    {"landingIndex", landings.empty() ? 0 : index},
                    {"rules", Json::array()},
                    {"landings", Json::array()}};
        for (const auto& l : landings) {
            auto host = field(l, "server").trimmed();
            if (host.startsWith('[') && host.endsWith(']'))
                host = host.mid(1, host.size() - 2);
            if (!ipBits(host)) {
                if (QRegularExpression("^[0-9.]+$").match(host).hasMatch())
                    bad("落地代理 IP 地址无效");
                host = domain(host);
            }
            if (host.isEmpty())
                bad("落地代理服务器地址无效");
            const auto port = l.value("port", 0LL);
            if (port <= 0 || port > 65535)
                bad("落地代理端口应在 1 至 65535 之间");
            auto user = field(l, "username"), pass = field(l, "password"), name = field(l, "name").trimmed();
            if (badText(user) || badText(pass) || badText(name) || user.toUtf8().size() > 255 ||
                pass.toUtf8().size() > 255)
                bad("请检查落地代理名称与凭据，用户名、密码不能超过 255 字节");
            if (!pass.isEmpty() && user.trimmed().isEmpty())
                bad("填写密码时必须填写用户名");
            out["landings"].push_back({{"name", name.toStdString()},
                                       {"server", host.toStdString()},
                                       {"port", port},
                                       {"username", user.toStdString()},
                                       {"password", pass.toStdString()}});
        }
        for (auto& rule : rules) {
            const auto prefix = "第 " + std::to_string(out["rules"].size() + 1) + " 条自定义规则";
            auto type = field(rule, "type"), target = field(rule, "target");
            auto value = field(rule, "value").trimmed();
            const bool on = rule.value("enabled", true);
            if (!QStringList{"DOMAIN-SUFFIX", "DOMAIN", "DOMAIN-KEYWORD", "IP-CIDR", "PROCESS-NAME"}.contains(
                    type))
                bad(prefix + "类型无效");
            if (!QStringList{"DIRECT", "REJECT", "PROXY", "LANDING"}.contains(target))
                bad(prefix + "目标无效");
            if (enabled && on && target == "LANDING" && !landing)
                bad(prefix + "指定了落地代理，请先启用落地代理或停用这条规则");
            if (value.isEmpty() || value.contains(',') || badText(value) || value.contains("://") ||
                (type != "PROCESS-NAME" && value.contains(QRegularExpression("\\s"))))
                bad(prefix + "内容无效");
            if (type == "IP-CIDR") {
                auto pieces = value.split('/');
                int bits = ipBits(pieces.first());
                if (!bits || pieces.size() > 2)
                    bad(prefix + "的 IP 地址无效");
                if (pieces.size() == 1)
                    value += "/" + QString::number(bits);
                else if (!QRegularExpression("^[0-9]{1,3}$").match(pieces[1]).hasMatch() ||
                         pieces[1].toInt() > bits)
                    bad(prefix + "的网络前缀长度无效");
                else
                    value = pieces[0] + "/" + QString::number(pieces[1].toInt());
            } else if (type == "DOMAIN" || type == "DOMAIN-SUFFIX") {
                if (type == "DOMAIN-SUFFIX" && value.startsWith('.'))
                    value.remove(0, 1);
                value = domain(value);
                if (value.isEmpty())
                    bad(prefix + "域名无效，请使用不含协议和路径的域名");
            } else if (type == "DOMAIN-KEYWORD")
                value = value.toLower();
            out["rules"].push_back({{"type", type.toStdString()},
                                    {"value", value.toStdString()},
                                    {"target", target.toStdString()},
                                    {"enabled", on}});
        }
        return out;
    } catch (const Json::exception&) {
        bad("自定义设置中含有无效字段");
    }
}
Exits addPolicy(Json& config, const Json& input, const std::vector<string>& selectors, const string& primary,
                const string& active, bool automaticOnly) {
    Exits exits;
    const auto policy = normalizePolicy(input);
    if (policy.at("landingEnabled") == true) {
        std::set<string> used;
        for (auto section : {"proxies", "proxy-groups"})
            for (const auto& item : config.at(section))
                used.insert(item.at("name").get<string>());
        auto unique = [&](string s) {
            while (used.contains(s))
                s.push_back('_');
            return s;
        };
        exits.via = unique("MaoLink-入口");
        exits.landing = unique("MaoLink-落地");
        auto choices = selectors;
        const auto it = std::find(choices.begin(), choices.end(), active);
        if (it == choices.end())
            bad("找不到落地代理的入口组");
        std::iter_swap(choices.begin(), it);
        config["proxy-groups"].push_back(
            {{"name", exits.via}, {"type", "select"}, {"proxies", choices}, {"hidden", true}});
        const auto& item = policy.at("landings").at(policy.at("landingIndex").get<size_t>());
        Json outbound = {{"name", exits.landing},   {"type", "socks5"},          {"server", item.at("server")},
                         {"port", item.at("port")}, {"dialer-proxy", exits.via}, {"udp", true}};
        if (item.at("username") != "") {
            outbound["username"] = item.at("username");
            outbound["password"] = item.at("password");
        }
        config["proxies"].push_back(std::move(outbound));
        auto main = std::find(selectors.begin(), selectors.end(), primary) != selectors.end() ? primary
                                                                                              : selectors.front();
        // Automatic-only profiles have a synthetic selector. Their original MATCH still
        // targets the first real group, which must receive the exit rewrite.
        if (automaticOnly)
            main = config.at("proxy-groups").front().at("name").get<string>();
        redirectMain(config, main, exits.landing);
    }
    if (policy.at("rulesEnabled") == true) {
        auto list = Json::array();
        for (const auto& item : policy.at("rules")) {
            if (item.at("enabled") != true)
                continue;
            auto target = item.at("target").get<string>();
            if (target == "PROXY")
                target = exits.via.empty() ? "GLOBAL" : exits.via;
            if (target == "LANDING")
                target = exits.landing;
            list.push_back(item.at("type").get<string>() + "," + item.at("value").get<string>() + "," + target);
        }
        auto& rules = config.at("rules");
        list.insert(list.end(), rules.cbegin(), rules.cend());
        rules = std::move(list);
    }
    return exits;
}
} // namespace ml
