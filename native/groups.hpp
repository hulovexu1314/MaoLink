#pragma once

#include <nlohmann/json.hpp>
#include <set>
#include <string>
#include <vector>

namespace ml {
// A diagnostic may name a group or a missing reference, never a raw subscription field or rule.
std::string diagnosticName(const std::string& name);

// Providers map local inline provider names to their already validated node names.
nlohmann::json inlineGroups(const nlohmann::json& groups, const nlohmann::json& leaves,
                            std::set<std::string>& targets,
                            const nlohmann::json& providers = nlohmann::json::object());

// Apply to a fresh, validated runtime graph, after provider expansion. Pass all
// leaves to reserve even unused names. Private selectors follow the original groups.
void filterAutomaticGroups(nlohmann::json& groups, const std::set<std::string>& excluded,
                           const nlohmann::json& leaves = nlohmann::json::array());

// Runtime-only global routing for a protected VPN session. Even a subscription
// whose automatic group offers DIRECT must never select a direct outbound.
inline bool directTarget(const std::string& target) {
    return target == "DIRECT" || target == "COMPATIBLE" || target == "PASS" || target == "PASS-RULE";
}
void filterDirectTargets(nlohmann::json& groups);
void proxyOnly(nlohmann::json& config, const std::vector<std::string>& selectors,
               const std::string& active, const std::string& landing);
} // namespace ml
