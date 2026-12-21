#pragma once
#include <nlohmann/json.hpp>

namespace ml {
// Project only HTTPS resolvers for proxy server names. Never copy a subscription's
// local listeners, arbitrary host rewrites or traffic DNS rules into the runtime.
nlohmann::json nodeDns(const nlohmann::json& profile);
void applyNodeDns(nlohmann::json& runtime, const nlohmann::json& settings);
} // namespace ml
