#pragma once
#include "policy.hpp"
#include "groups.hpp"
#include <algorithm>

namespace ml {
inline bool servicePolicyRegression() {
    using Json = nlohmann::json;
    auto fixture = [] {
        return Json{{"proxies", Json::array({{{"name","A"},{"type","http"},{"server","192.0.2.1"},{"port",3128}}})},
                    {"proxy-groups", Json::array({{{"name","Main"},{"type","select"},{"proxies",{"A","DIRECT"}}}})},
                    {"rules", {"MATCH,DIRECT"}}};
    };
    Json config = fixture();
    const auto untouched = config;
    addPolicy(config, Json::object(), {"Main"}, "Main", "Main");
    if (config != untouched || serviceCatalog().size() < 4)
        return false;
    // Pre-2.7 profiles have no services at all. The initial preview allowed a
    // name-only node selection. Both must keep loading after the upgrade.
    if (!normalizePolicy({{"rulesEnabled", false}}).at("services").empty())
        return false;
    const auto endpoint = Json::array({"http","192.0.2.1",3128});
    const auto pinned = Json{{"target","NODE:A"},{"endpointId",serviceEndpointId(endpoint)}};
    if (pinned.at("endpointId") != "01daaa442c7e0ff3147c0a56d6f2cfc89a3b3817d1438c16f7693800023ee216")
        return false;
    auto bound = normalizePolicy({{"services", {{"ai", pinned}}}});
    if (normalizePolicy(Json::parse(bound.dump())) != bound)
        return false;
    for (const auto& change : {Json::object(), Json{{"server","192.0.2.2"}}, Json{{"port",3129}},
                               Json{{"type","socks5"}}, Json{{"name","B"}}}) {
        config = fixture();
        config.at("proxies").at(0).update(change);
        addPolicy(config, bound, {"Main"}, "Main", "Main");
        if (config.at("rules").front() != (change.empty() ? "DOMAIN-SUFFIX,openai.com,A" :
                                                           "DOMAIN-SUFFIX,openai.com,REJECT"))
            return false;
    }
    for (const auto& broken : {Json{{"target","NODE:A"}}, Json{{"target","NODE:A"},{"endpointId","short"}},
                               Json{{"target","DIRECT"},{"endpointId",pinned.at("endpointId")}}}) {
        try {
            normalizePolicy({{"services", {{"ai", broken}}}});
            return false;
        } catch (const std::runtime_error&) {}
    }
    config = fixture();
    Json local = {{"rulesEnabled",true}, {"rules", Json::array({
        {{"type","DOMAIN"},{"value","CHATGPT.com"},{"target","PROXY"}},
        {{"type","IP-CIDR"},{"value","2001:0DB8:0:0:0:0:0:1"},{"target","REJECT"}}})},
        {"services",{{"ai","NODE:A"},{"video","GROUP:Main"},{"dev","DIRECT"},
                     {"games","NODE:Missing"},{"social","GROUP:A"}}}};
    const auto clean = normalizePolicy(local);
    if (normalizePolicy(clean) != clean)
        return false;
    addPolicy(config, clean, {"Main"}, "Main", "Main");
    const auto& rules = config.at("rules");
    auto has = [&](const std::string& rule) {
        const auto& current = config.at("rules");
        return std::find(current.begin(), current.end(), rule) != current.end();
    };
    if (rules.front() != "DOMAIN,chatgpt.com,GLOBAL" || rules.at(1) != "IP-CIDR,2001:db8::1/128,REJECT" ||
        rules.back() != "MATCH,DIRECT" || !has("DOMAIN-SUFFIX,chatgpt.com,A") ||
        !has("DOMAIN-SUFFIX,netflix.com,Main") || !has("DOMAIN-SUFFIX,github.com,DIRECT") ||
        !has("DOMAIN-SUFFIX,steampowered.com,REJECT") || !has("DOMAIN-SUFFIX,telegram.org,REJECT"))
        return false;
    proxyOnly(config, {"Main"}, "Main", "");
    if (config.at("rules") != Json::array({"MATCH,GLOBAL"}) || config.at("mode") != "global")
        return false;
    for (const auto* target : {"NODE:", "GROUP:PASS", "NODE:x,DIRECT", "NODE:bad\nvalue", "LANDING", "invalid"}) {
        local["services"]["ai"] = target;
        try {
            normalizePolicy(local);
            return false;
        } catch (const std::runtime_error&) {}
    }
    config = fixture();
    auto exits = addPolicy(config, {{"landingEnabled",true},
        {"landings",Json::array({{{"server","127.0.0.1"},{"port",1080}}})},
        {"services",{{"ai","LANDING"},{"video","PROXY"}}}}, {"Main"}, "Main", "Main");
    return !exits.landing.empty() && !exits.via.empty() &&
           has("DOMAIN-SUFFIX,chatgpt.com,"+exits.landing) &&
           has("DOMAIN-SUFFIX,netflix.com,"+exits.via);
}
} // namespace ml
