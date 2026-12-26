#pragma once
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

namespace ml {
struct Exits {
    std::string via, landing;
};
// Shared stable service IDs, display labels and the exact suffixes used by both clients.
const nlohmann::json& serviceCatalog();
// Endpoint triples have the same type/server/port shape as the node health index.
std::string serviceEndpointId(const nlohmann::json& endpoint);
std::string serviceTarget(const nlohmann::json& selection);
bool serviceNodeMatches(const nlohmann::json& selection, const nlohmann::json& endpoint);
nlohmann::json normalizePolicy(const nlohmann::json& input);
Exits addPolicy(nlohmann::json& runtime, const nlohmann::json& input, const std::vector<std::string>& selectors,
                const std::string& primary, const std::string& active, bool automaticOnly = false);
} // namespace ml
