#pragma once
#include <QStringList>
#include <nlohmann/json.hpp>

namespace ml {
// Separate from account profiles and the raw subscription. Empty lists inherit the provider's DNS.
struct RuntimeOptions {
    bool ipv6 = false, dnsOverride = false, allowDirectFallback = false;
    QStringList servers, nodeServers;
    int level = 1; // debug, info, warning, error, silent
    bool operator==(const RuntimeOptions&) const = default;
    nlohmann::json serialize() const;
    static RuntimeOptions from(const nlohmann::json& doc);
    void apply(nlohmann::json& config) const;
};
QStringList parseResolvers(const QString& addresses);
} // namespace ml
