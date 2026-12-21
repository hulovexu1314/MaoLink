#include "node_dns.hpp"
#include <QRegularExpression>
#include <QUrl>
#include <algorithm>
#include <set>
#include <stdexcept>

namespace ml {
namespace {
using Json = nlohmann::json;
bool publicAddress(const Json& value) {
    if (!value.is_string())
        return false;
    auto ip = QString::fromStdString(value.get<std::string>()).split('.');
    if (ip.size() != 4)
        return false;
    int part[4]{};
    for (int i = 0; i < 4; ++i) {
        bool ok = false;
        part[i] = ip[i].toInt(&ok);
        if (!ok || part[i] < 0 || part[i] > 255 || ip[i] != QString::number(part[i]))
            return false;
    }
    auto a = part[0], b = part[1];
    return a > 0 && a < 224 && a != 10 && a != 127 && !(a == 100 && b >= 64 && b <= 127) &&
           !(a == 169 && b == 254) && !(a == 172 && b >= 16 && b <= 31) && !(a == 192 && (b == 168 || b == 0)) &&
           !(a == 198 && (b == 18 || b == 19 || (b == 51 && part[2] == 100))) &&
           !(a == 203 && b == 0 && part[2] == 113);
}
} // namespace
Json nodeDns(const Json& profile) {
    const auto dns = profile.find("dns");
    if (dns == profile.end() || !dns->is_object() || !dns->contains("enable") || dns->at("enable") != true)
        return Json::object();
    auto list = dns->find("proxy-server-nameserver");
    if (list == dns->end() || !list->is_array() || list->size() > 8)
        return Json::object();
    static const QRegularExpression domain(R"(^([a-z0-9](?:[a-z0-9-]{0,61}[a-z0-9])?\.)+[a-z]{2,63}$)");
    std::set<std::string> hosts;
    Json accepted = Json::array();
    for (const auto& entry : *list) {
        if (!entry.is_string())
            continue;
        const auto& value = entry.get_ref<const std::string&>();
        if (value.size() > 512 || !value.starts_with("https://") ||
            value.find_first_of(" \t\r\n\\@?#") != std::string::npos)
            continue;
        QUrl url(QString::fromStdString(value), QUrl::StrictMode);
        auto name = url.host(QUrl::EncodeUnicode);
        if (!url.isValid() || url.port(443) != 443 || !url.userInfo().isEmpty() || name.size() > 253 ||
            !domain.match(name).hasMatch() || name.endsWith(".localhost") || name.endsWith(".local") ||
            name.endsWith(".internal") ||
            !(url.path().startsWith("/dns-query") || url.path().endsWith("/dns-query")))
            continue;
        hosts.insert(name.toStdString());
        accepted.push_back(entry);
    }
    if (accepted.empty())
        return Json::object();
    Json out = {{"dns", {{"enable", true}, {"proxy-server-nameserver", accepted}}}};
    if (auto hints = profile.find("hosts"); hints != profile.end() && hints->is_object()) {
        for (auto& host : hosts) {
            auto it = hints->find(host);
            if (it == hints->end())
                continue;
            if (publicAddress(*it) || (it->is_array() && !it->empty() && it->size() <= 8 &&
                                       std::all_of(it->begin(), it->end(), publicAddress)))
                out["hosts"][host] = *it;
        }
    }
    return out;
}
void applyNodeDns(Json& runtime, const Json& settings) {
    if (settings.empty())
        return;
    if (nodeDns(settings) != settings)
        throw std::runtime_error("节点解析设置无效，请重新同步配置");
    auto& dns = runtime["dns"];
    if (!dns.is_object())
        dns = {{"enable", true}, {"listen", ""}, {"ipv6", false}, {"nameserver", {"system"}}};
    dns["default-nameserver"] = {"system", "223.5.5.5", "119.29.29.29"};
    dns["proxy-server-nameserver"] = settings.at("dns").at("proxy-server-nameserver");
    if (settings.contains("hosts"))
        runtime["hosts"] = settings.at("hosts");
}
} // namespace ml
