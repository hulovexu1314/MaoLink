#pragma once

#include <nlohmann/json.hpp>
#include <string>

namespace ml {
// Compile-time extension point for user-mode cores with a compatible controller.
// Keep process isolation, binary verification and the service trust policy in Engine.
// The elevated service is independently pinned to its bundled Mihomo executable.
struct MihomoBackend {
    static constexpr auto version = "v1.19.35";
    static constexpr auto executable = L"mihomo-windows-amd64-compatible-v1.19.35.exe";
    static constexpr auto digest = "c9fd94ddd922bbf0151d046f3b3db4f4be02da9f8bfc32cf288acde0cd507f27";

    static constexpr const wchar_t* arguments(bool validate) {
        return validate ? L" -d . -f - -t" : L" -d . -f -";
    }
    static std::string configuration(const nlohmann::json& config) { return config.dump(); }
    static bool matches(const nlohmann::json& active, int port, const std::string& mode) {
        return active.at("mode") == mode && active.at("mixed-port") == port &&
               active.at("allow-lan") == false && active.at("bind-address") == "127.0.0.1" &&
               active.at("tun").at("enable") == false;
    }
};

using CoreBackend = MihomoBackend;
} // namespace ml
