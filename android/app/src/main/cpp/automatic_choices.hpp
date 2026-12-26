#pragma once

#include "groups.hpp"
#include <map>

namespace ml::mobile {
// Run on the expanded graph, including private copies made by the exclusion
// filter. A branch is an exit only if it reaches a proxy. Keep explicit reject
// policies selectable but never put them ahead of a working default.
inline std::set<std::string> strictGroups(nlohmann::json& groups, const nlohmann::json& leaves) {
    using Json = nlohmann::json;
    std::map<std::string, size_t> index;
    std::set<std::string> exits, unavailable;
    for (const auto& leaf : leaves)
        exits.insert(leaf.at("name").get<std::string>());
    for (size_t i = 0; i < groups.size(); ++i)
        index.emplace(groups.at(i).at("name").get<std::string>(), i);

    // Imported graphs are acyclic and depth checked. Visit each group once,
    // irrespective of the number of manual or automatic parents.
    auto visit = [&](auto&& self, const std::string& name) -> bool {
        if (exits.contains(name)) return true;
        const auto pos = index.find(name);
        if (pos == index.end() || !unavailable.insert(name).second) return false;
        auto& members = groups.at(pos->second).at("proxies");
        auto usable = Json::array(), blocked = Json::array();
        for (const auto& member : members) {
            const auto& target = member.get_ref<const std::string&>();
            if (self(self, target)) usable.push_back(member);
            else if (target == "REJECT" || target == "REJECT-DROP") blocked.push_back(member);
        }
        const bool hasExit = !usable.empty();
        if (hasExit) {
            unavailable.erase(name);
            exits.insert(name);
        }
        usable.insert(usable.end(), blocked.cbegin(), blocked.cend());
        members.swap(usable);
        return hasExit;
    };
    for (const auto& entry : index)
        visit(visit, entry.first);
    return unavailable;
}

// Original member name -> runtime name, or "" for a removed branch. The
// shared filter can give a nested manual selector a collision-free private
// name. Mark its source on a disposable copy, never in the engine config.
inline nlohmann::json automaticChoices(nlohmann::json config, const std::set<std::string>& excluded) {
    using Json = nlohmann::json;
    auto& groups = config.at("proxy-groups");
    const auto publicCount = groups.size();
    Json changes = Json::object();
    for (auto& group : groups) {
        if (group.at("type") == "select")
            group["_original"] = group.at("name");
        if (group.at("type") == "url-test")
            for (const auto& member : group.at("proxies"))
                changes[member.get<std::string>()] = "";
    }
    filterAutomaticGroups(groups, excluded, config.at("proxies"));
    for (const auto& group : groups)
        if (group.at("type") == "url-test")
            for (const auto& member : group.at("proxies"))
                changes.erase(member.get<std::string>());
    for (size_t i = publicCount; i < groups.size(); ++i) {
        const auto& copy = groups.at(i);
        changes[copy.at("_original").get<std::string>()] = copy.at("name");
    }
    return {{"aliases", std::move(changes)}, {"unavailable", strictGroups(groups, config.at("proxies"))}};
}
} // namespace ml::mobile
