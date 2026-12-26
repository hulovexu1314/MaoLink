#pragma once
#include <QRegularExpression>
#include <QUrl>
#include <nlohmann/json.hpp>

namespace account {
// Browser links may carry a query or fragment. The decoder and the browser
// button must agree on which service-provided links they can use.
inline QUrl linkOf(const nlohmann::json& value) {
    if (!value.is_string() || value.get_ref<const std::string&>().size() > 8192)
        return {};
    QUrl u(QString::fromStdString(value.get_ref<const std::string&>()), QUrl::StrictMode);
    if (u.scheme() != "https" || !u.isValid() || !u.userInfo().isEmpty())
        return {};
    const QString host = u.host();
    if (!host.contains('.') || host.contains(':') || host.endsWith('.') || host.endsWith(".localhost") ||
        host.endsWith(".local") || host.endsWith(".internal"))
        return {};
    // Match the desktop client's public-address policy for literal addresses.
    static const QRegularExpression ipv4(R"(^[0-9.]+$)");
    if (ipv4.match(host).hasMatch()) {
        const auto octets = host.split('.');
        if (octets.size() != 4)
            return {};
        for (const auto& part : octets) {
            bool valid = false;
            if (part.toUInt(&valid) > 255 || !valid)
                return {};
        }
        const int a = octets[0].toInt(), b = octets[1].toInt();
        if (a == 0 || a == 10 || a == 127 || a >= 224 || (a == 100 && b >= 64 && b <= 127) ||
            (a == 169 && b == 254) || (a == 172 && b >= 16 && b <= 31) ||
            (a == 192 && (b == 168 || (b == 0 && octets[2] == "0"))) || (a == 198 && (b == 18 || b == 19)))
            return {};
    }
    return u;
}
} // namespace account
