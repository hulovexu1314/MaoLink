#pragma once

#include <nlohmann/json.hpp>
#include <string>
#include <stdexcept>

namespace ml {
// Only these compiled-in backends may be installed into the privileged service.
enum class Backend { Mihomo, Concord };
struct MihomoBackend {
    static constexpr auto version = "v1.19.35";
    static constexpr auto executable = L"mihomo-windows-amd64-compatible-v1.19.35.exe";
    static constexpr auto digest = "c9fd94ddd922bbf0151d046f3b3db4f4be02da9f8bfc32cf288acde0cd507f27";

    static constexpr const wchar_t* arguments(bool validate) {
        return validate ? L" -d . -f - -t" : L" -d . -f -";
    }
};

// Both backends implement this authenticated loopback API.
struct CoreController {
    static std::string configuration(const nlohmann::json& config) { return config.dump(); }
    static bool matches(const nlohmann::json& active, int port, const std::string& mode) {
        return active.at("mode") == mode && active.at("mixed-port") == port &&
               active.at("allow-lan") == false && active.at("bind-address") == "127.0.0.1" &&
               active.at("tun").at("enable") == false;
    }
};

struct ConcordBackend {
    static constexpr auto version = "v0.1.1+3";
    static constexpr auto executable = L"concord-v0.1.1.3-x86_64-pc-windows-msvc.exe";
    static constexpr auto digest = "f1f4bdc92fa0b06cf4cd639998fe8493a400c2288c431529c981d642d58d674b";
    static constexpr const wchar_t* arguments(bool validate) {
        // Without -c in run mode the working profile is read once and never copied.
        return validate ? L" -t -c config.yaml" : L" run -d .";
    }
    static void checkReport(const std::string& output) {
        using Json = nlohmann::json;
        const auto result = Json::parse(output, nullptr, false);
        if (!result.is_object() || !result.contains("warnings") || !result.at("warnings").is_array())
            throw std::runtime_error("Concord 配置校验失败，请检查节点和分流规则或改用 Mihomo");
        // Concord can start successfully with a subset of nodes. Never silently
        // remove one from a user's selector or a filtered automatic group.
        for (const auto& warning : result.at("warnings")) {
            if (warning.value("code", "") == "proxy_quarantined" || warning.value("level", "") == "error")
                throw std::runtime_error("Concord 无法加载全部节点，请检查订阅或在开发者选项中使用 Mihomo");
        }
    }
};

} // namespace ml
