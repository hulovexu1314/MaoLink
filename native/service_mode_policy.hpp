#pragma once
#include "service_mode_protocol.hpp"
#include "export.hpp"
#include <charconv>
#include <unordered_set>

namespace ml::serviceMode::wire {
using Json = nlohmann::json;
using namespace std::string_view_literals;
inline Json parse(std::string_view raw) {
    return Json::parse(raw, [](int depth, Json::parse_event_t, Json&) {
        require(depth < 32);
        return true;
    });
}
inline bool allowed(std::string_view s, std::initializer_list<std::string_view> list) {
    return std::find(list.begin(), list.end(), s) != list.end();
}
inline void keys(const Json& object, std::initializer_list<std::string_view> names) {
    require(object.is_object());
    for (auto& [k, v] : object.items())
        require(allowed(k, names));
}
inline void strings(const Json& list, size_t count, size_t size) {
    require(list.is_array() && list.size() <= count);
    for (auto& item : list)
        require(item.is_string() && item.get_ref<const string&>().size() <= size);
}
inline bool mode(const Json& value) {
    return value == "rule" || value == "direct" || value == "global";
}
inline string segment(std::string_view s) {
    require(!s.empty() && s != "." && s != ".." && s.size() <= 1024);
    string result;
    constexpr auto digits = "0123456789ABCDEF";
    for (unsigned char c : s)
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-' ||
            c == '~')
            result += char(c);
        else {
            result += '%';
            result += digits[c >> 4];
            result += digits[c & 15];
        }
    return result;
}
inline unsigned short portOf(const string& endpoint) {
    constexpr auto prefix = "127.0.0.1:"sv;
    require(endpoint.starts_with(prefix));
    unsigned value = 0;
    auto end = endpoint.data() + endpoint.size();
    const auto result = std::from_chars(endpoint.data() + prefix.size(), end, value);
    require(result.ec == std::errc{} && result.ptr == end && value >= 1024 && value <= 65535 &&
            endpoint.substr(prefix.size()) == std::to_string(value));
    return static_cast<unsigned short>(value);
}

// This boundary accepts a small projection of MaoLink's generated JSON, never raw subscriptions,
// external providers, arbitrary files, arbitrary REST calls, or a client-selected executable.
struct Policy {
    unsigned short controller{};
    bool tun{};
    std::unordered_set<string> targets{"GLOBAL"};

    void validate(const Json& input) {
        keys(input, {"bind-address",
                     "allow-lan",
                     "mixed-port",
                     "external-controller",
                     "secret",
                     "mode",
                     "proxies",
                     "proxy-groups",
                     "rules",
                     "sub-rules",
                     "rule-providers",
                     "log-level",
                     "geo-auto-update",
                     "unified-delay",
                     "find-process-mode",
                     "profile",
                     "tun",
                     "dns",
                     "hosts",
                     "ipv6"});
        require(input.at("bind-address") == "127.0.0.1" && input.at("allow-lan") == false &&
                input.at("geo-auto-update") == false && input.at("unified-delay").is_boolean() &&
                input.at("find-process-mode") == "always" && mode(input.at("mode")) &&
                input.at("profile") == Json{{"store-selected", false}, {"store-fake-ip", false}} &&
                (!input.contains("ipv6") || input.at("ipv6").is_boolean()) &&
                allowed(input.at("log-level").get<string>(), {"silent", "error", "warning", "info", "debug"}));
        controller = portOf(input.at("external-controller"));
        const auto& mixed = input.at("mixed-port");
        require(mixed.is_number_integer() && mixed >= 1024 && mixed <= 65535 && mixed != controller);
        tun = input.contains("tun");
        if (tun)
            require(input.at("tun") == Json{{"enable", false},
                                            {"device", "MaoLink"},
                                            {"stack", "gvisor"},
                                            {"auto-route", true},
                                            {"auto-detect-interface", true},
                                            {"dns-hijack", {"any:53"}}});
        if (input.contains("dns")) {
            const auto& dns = input.at("dns");
            keys(dns, {"enable", "listen", "ipv6", "enhanced-mode", "nameserver", "default-nameserver",
                       "proxy-server-nameserver"});
            require(dns.at("listen") == "" && dns.at("enable").is_boolean() &&
                    (!dns.contains("ipv6") || dns.at("ipv6").is_boolean()) &&
                    (!dns.contains("enhanced-mode") || dns.at("enhanced-mode") == "fake-ip" ||
                     dns.at("enhanced-mode") == "redir-host"));
            for (const auto key : {"nameserver", "default-nameserver", "proxy-server-nameserver"}) {
                if (!dns.contains(key))
                    continue;
                strings(dns.at(key), 16, 512);
                for (const auto& value : dns.at(key)) {
                    const auto& s = value.get_ref<const string&>();
                    const bool protectedResolver = key == string("nameserver") &&
                        (s == "https://1.1.1.1/dns-query#GLOBAL" || s == "https://8.8.8.8/dns-query#GLOBAL");
                    require(protectedResolver || (!s.empty() && s.find_first_of("\\ \t\r\n@?#") == string::npos &&
                            (s == "system" || s.starts_with("https://") || s.starts_with("tls://") ||
                             s.starts_with("udp://") || s.starts_with("tcp://") ||
                             s.find_first_not_of("0123456789abcdefABCDEF:.[]") == string::npos)));
                }
            }
        }
        if (input.contains("hosts")) {
            require(input.at("hosts").is_object() && input.at("hosts").size() <= 8);
            for (const auto& value : input.at("hosts"))
                if (!value.is_string())
                    strings(value, 8, 64);
        }
        const auto& groups = input.at("proxy-groups");
        require(groups.is_array() && !groups.empty() && groups.size() <= 8192);
        for (const auto& group : groups) {
            keys(group, {"name", "type", "proxies", "hidden", "disable-udp", "url", "lazy", "interval",
                         "max-failed-times", "timeout", "tolerance", "strategy"});
            require(allowed(group.at("type").get<string>(), {"select", "url-test", "fallback", "load-balance"}) &&
                    (!group.contains("url") || group.at("url") == "https://www.gstatic.com/generate_204"));
            strings(group.at("proxies"), 16384, 1024);
            targets.insert(segment(group.at("name").get_ref<const string&>()));
        }
        auto nodes = input.at("proxies");
        require(nodes.is_array() && !nodes.empty() && nodes.size() <= 8193);
        // Landing is the only allowed dialer relation. All remaining node options go through
        // exactly the same protocol, transport and scalar allowlists as the native exporter.
        if (nodes.back().contains("dialer-proxy")) {
            auto& landing = nodes.back();
            require(landing.at("type") == "socks5" &&
                    targets.contains(segment(landing.at("dialer-proxy").get_ref<const string&>())));
            landing.erase("dialer-proxy");
            require(mx::validNode(landing));
            targets.insert(segment(landing.at("name").get_ref<const string&>()));
            nodes.erase(nodes.end() - 1);
        }
        require(!nodes.empty() && mx::runtimeFiles(nodes).count == int(nodes.size()));
        for (const auto& node : nodes)
            targets.insert(segment(node.at("name").get_ref<const string&>()));
        strings(input.at("rules"), 100200, 8192);
        if (input.contains("sub-rules")) {
            require(input.at("sub-rules").is_object());
            for (const auto& list : input.at("sub-rules"))
                strings(list, 100000, 8192);
        }
        if (input.contains("rule-providers")) {
            require(input.at("rule-providers").is_object());
            for (const auto& [name, provider] : input.at("rule-providers").items()) {
                keys(provider, {"type", "behavior", "payload"});
                require(!name.empty() && name.find_first_of("/\\:") == string::npos && name != "." &&
                        name != ".." && provider.at("type") == "inline" &&
                        allowed(provider.at("behavior").get<string>(), {"domain", "ipcidr", "classical"}));
                strings(provider.at("payload"), 100000, 8192);
            }
        }
    }

    bool accepts(std::string_view method, std::string_view path, const Json& body) const {
        if (path == "/configs") {
            if (method == "GET")
                return body.is_null();
            if (method != "PATCH" || !body.is_object() || body.size() != 1)
                return false;
            return (body.contains("mode") && mode(body.at("mode"))) ||
                   (tun &&
                    (body == Json{{"tun", {{"enable", true}}}} || body == Json{{"tun", {{"enable", false}}}}));
        }
        if (path == "/connections")
            return body.is_null() && (method == "GET" || method == "DELETE");
        if (path.starts_with("/connections/")) {
            const auto id = path.substr(13);
            return method == "DELETE" && body.is_null() && !id.empty() && id.size() <= 80 &&
                   id.find_first_not_of("0123456789abcdefABCDEF-") == std::string_view::npos;
        }
        if (path == "/proxies")
            return method == "GET" && body.is_null();
        if (!path.starts_with("/proxies/"))
            return false;
        const auto tail = path.substr(9);
        const auto split = tail.find('/');
        if (!targets.contains(string(tail.substr(0, split))))
            return false;
        if (split != std::string_view::npos)
            return method == "GET" && body.is_null() &&
                   allowed(tail.substr(split),
                           {"/delay?timeout=5000&url=https%3A%2F%2Fwww.gstatic.com%2Fgenerate_204",
                            "/delay?timeout=5000&url=http%3A%2F%2Fwww.gstatic.com%2Fgenerate_204",
                            "/delay?timeout=6000&url=https%3A%2F%2Fwww.gstatic.com%2Fgenerate_204"});
        if (method == "PUT")
            return body.is_object() && body.size() == 1 && body.contains("name") && body.at("name").is_string() &&
                   body.at("name").get_ref<const string&>().size() <= 1024;
        return (method == "GET" || method == "DELETE") && body.is_null();
    }
};
} // namespace ml::serviceMode::wire
