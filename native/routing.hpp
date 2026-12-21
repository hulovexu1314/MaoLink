#pragma once
#include <nlohmann/json.hpp>
#include <string>

namespace ml {
struct Geography {
    bool country = false, sites = false;
};

// Rebuild the routing sections only. Never forward arbitrary subscription settings.
Geography routing(nlohmann::json& config, const nlohmann::json& overlay);
// Interpret a bounded in-memory copy of mihomo -t output without returning any raw text.
void checkRoutingReport(const nlohmann::json& config, const std::string& report, bool failed);
void redirectMain(nlohmann::json& config, const std::string& primary, const std::string& landing);
} // namespace ml
