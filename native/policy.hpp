#pragma once
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

namespace ml {
struct Exits {
    std::string via, landing;
};
nlohmann::json normalizePolicy(const nlohmann::json& input);
Exits addPolicy(nlohmann::json& runtime, const nlohmann::json& input, const std::vector<std::string>& selectors,
                const std::string& primary, const std::string& active, bool automaticOnly = false);
} // namespace ml
