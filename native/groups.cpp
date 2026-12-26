#include "groups.hpp"
#include <QElapsedTimer>
#include <QRegularExpression>
#include <QStringList>
#include <algorithm>
#include <charconv>
#include <map>
#include <stdexcept>
#include <vector>

namespace ml {
using std::string;
using Json = nlohmann::json;

string diagnosticName(const string& name) {
    if (name.empty())
        return "「空名称」";
    if (name.size() > 800)
        return "「名称过长」";
    const auto s = QString::fromStdString(name);
    static const QRegularExpression sensitive(
        R"([<>\x00-\x1f\x7f@?=#\\\x{2028}-\x{202e}\x{2066}-\x{2069}]|://|(?i:password|token|secret|bearer|authorization)|[A-Za-z0-9_-]{28,})");
    if (s.contains(sensitive))
        return "「名称已隐藏」";
    // Truncate on Unicode code point boundaries (many labels start with a flag).
    const auto chars = s.toStdU32String();
    const auto shortName = chars.size() <= 40 ? s : QString::fromUcs4(chars.data(), 40) + "…";
    return "「" + shortName.toStdString() + "」";
}

namespace {
string location(size_t pos, const string& name) {
    return "第 " + std::to_string(pos + 1) + " 个代理组" + diagnosticName(name);
}

bool flag(const Json& group, const char* field) {
    const auto it = group.find(field);
    if (it == group.end() || it->is_null())
        return false;
    if (!it->is_boolean())
        throw std::runtime_error(string(field) + " 应为 true 或 false");
    return it->get<bool>();
}

int number(const Json& group, const char* field, int defaultValue, int low, int high) {
    const auto it = group.find(field);
    if (it == group.end() || it->is_null())
        return defaultValue;
    const auto text = it->is_string() ? it->get<string>() : it->is_number_integer() ? it->dump() : "";
    int value = 0;
    auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (error != std::errc{} || end != text.data() + text.size() || value < 0)
        throw std::runtime_error(string(field) + " 应为非负整数");
    return std::clamp(value, low, high);
}

string option(const Json& group, const char* field, size_t length = 1024) {
    const auto it = group.find(field);
    if (it == group.end() || it->is_null())
        return {};
    if (!it->is_string() || it->get_ref<const string&>().size() > length)
        throw std::runtime_error(string(field) + " 应为长度受限的文本");
    return it->get<string>();
}

using Filters = std::vector<QRegularExpression>;
Filters filters(const Json& group, const char* key) {
    Filters result;
    const auto source = option(group, key);
    if (source.empty())
        return result;
    for (const auto& pattern : QString::fromStdString(source).split(QChar(96))) {
        // Limits apply to every match. Do not forward regexes or provider options to mihomo.
        if (pattern.isEmpty() || pattern.contains("(*") || result.size() >= 16)
            throw std::runtime_error(string(key) + " 表达式为空、过多或含不支持的控制指令");
        QRegularExpression rx("(*LIMIT_MATCH=100000)(*LIMIT_DEPTH=256)" + pattern,
                              QRegularExpression::UseUnicodePropertiesOption);
        if (!rx.isValid())
            throw std::runtime_error(string(key) + " 不是有效的筛选表达式");
        result.push_back(std::move(rx));
    }
    return result;
}

size_t rankOf(const Filters& list, const QString& name, const QElapsedTimer& timer) {
    for (size_t i = 0; i < list.size(); ++i) {
        if (timer.hasExpired(3000))
            throw std::runtime_error("筛选超时，请简化表达式");
        const auto match = list[i].match(name);
        if (!match.isValid())
            throw std::runtime_error("筛选表达式过于复杂");
        if (match.hasMatch())
            return i;
    }
    return list.size();
}

// Mihomo's exclude-type compares the adapter's public type, not the YAML abbreviation.
string adapterType(const string& type) {
    if (type == "ss")
        return "shadowsocks";
    if (type == "select")
        return "selector";
    if (type == "url-test")
        return "urltest";
    if (type == "load-balance")
        return "loadbalance";
    if (type == "REJECT-DROP")
        return "rejectdrop";
    if (type == "PASS-RULE")
        return "passrule";
    return type;
}

struct Members {
    const Json& leaves;
    const Json& providers;
    std::map<string, string> types;
    std::set<string> supplied;
    size_t refs = 0, bytes = 0;
    QElapsedTimer timer;

    Members(const Json& nodes, const Json& lists) : leaves(nodes), providers(lists) {
        if (!providers.is_object() || providers.size() > 256)
            throw std::runtime_error("内联代理提供器格式错误或数量过多");
        for (const auto& node : leaves)
            types.emplace(node.at("name").get<string>(), adapterType(node.at("type").get<string>()));
        for (const auto& [name, list] : providers.items()) {
            if (!list.is_array())
                throw std::runtime_error("内联代理提供器" + diagnosticName(name) + " 缺少节点列表");
            for (const auto& node : list) {
                if (!node.is_string() || !types.contains(node.get_ref<const string&>()) ||
                    !supplied.insert(node.get_ref<const string&>()).second)
                    throw std::runtime_error("内联代理提供器" + diagnosticName(name) + " 含无效或重复的节点引用");
            }
        }
        timer.start();
    }

    Json expand(const Json& group, const std::set<string>& targets, const std::map<string, size_t>& index) {
        const bool all = flag(group, "include-all");
        const bool proxies = flag(group, "include-all-proxies") || all;
        const bool useAll = flag(group, "include-all-providers") || all;
        const auto include = filters(group, "filter");
        const auto exclude = filters(group, "exclude-filter");
        const auto excluded = QString::fromStdString(option(group, "exclude-type")).split('|', Qt::SkipEmptyParts);
        const auto fallback = option(group, "empty-fallback", 800);
        if (!fallback.empty() && (!targets.contains(fallback) || index.contains(fallback)))
            throw std::runtime_error("empty-fallback 引用了不存在的节点或代理组 " + diagnosticName(fallback));

        std::vector<string> use;
        if (auto it = group.find("use"); it != group.end() && !it->is_null()) {
            if (!it->is_array() || it->size() > 256)
                throw std::runtime_error("use 应为内联代理提供器名称列表");
            std::set<string> seen;
            for (const auto& value : *it) {
                if (!value.is_string())
                    throw std::runtime_error("use 含无效的提供器名称");
                const auto& name = value.get_ref<const string&>();
                if (!providers.contains(name))
                    throw std::runtime_error("use 引用了未知或非内联的代理提供器" + diagnosticName(name));
                if (!useAll && seen.insert(name).second)
                    use.push_back(name);
            }
        }
        if (useAll)
            for (const auto& [name, ignored] : providers.items())
                use.push_back(name);

        // Explicit references survive positive filters. Multiple provider filters sort
        // matched names by expression, leaving unmatched explicit references last.
        const bool sortByFilter = !use.empty() && include.size() > 1;
        std::vector<std::vector<string>> buckets(sortByFilter ? include.size() + 1 : 1);
        std::set<string> distinct;
        auto add = [&](const string& name, bool explicitEntry) {
            if (!targets.contains(name))
                throw std::runtime_error("找不到节点或代理组" + diagnosticName(name));
            if (!distinct.insert(name).second)
                return;
            const auto label = QString::fromStdString(name);
            const auto rank = explicitEntry && !sortByFilter ? 0 : rankOf(include, label, timer);
            if (!explicitEntry && !include.empty() && rank == include.size())
                return;
            if (rankOf(exclude, label, timer) != exclude.size())
                return;
            if (!excluded.empty()) {
                const auto type = types.find(name);
                const auto protocol = type == types.end() ? adapterType(name) : type->second;
                if (excluded.contains(QString::fromStdString(protocol), Qt::CaseInsensitive))
                    return;
            }
            bytes += name.size();
            if (++refs > 100000 || bytes > 12 * 1024 * 1024)
                throw std::runtime_error("代理组展开后的节点引用过多");
            buckets[sortByFilter ? rank : 0].push_back(name);
        };

        if (auto it = group.find("proxies"); it != group.end() && !it->is_null()) {
            if (!it->is_array() || it->size() > 100000)
                throw std::runtime_error("proxies 应为节点或代理组名称列表");
            for (const auto& item : *it) {
                if (!item.is_string())
                    throw std::runtime_error("proxies 含非文本引用");
                add(item.get_ref<const string&>(), true);
            }
        }
        if (proxies)
            for (const auto& leaf : leaves) {
                const auto& name = leaf.at("name").get_ref<const string&>();
                if (!supplied.contains(name))
                    add(name, false);
            }
        for (const auto& provider : use)
            for (const auto& leaf : providers.at(provider))
                add(leaf.get_ref<const string&>(), false);

        auto result = Json::array();
        for (auto& bucket : buckets)
            for (auto& name : bucket)
                result.push_back(std::move(name));
        if (result.empty()) {
            // Never silently turn an empty filter result into COMPATIBLE (direct).
            if (fallback.empty())
                throw std::runtime_error("没有可用成员，请检查节点引用、提供器及筛选条件");
            result.push_back(fallback);
        }
        return result;
    }
};

Json sanitize(const Json& group, Json members) {
    // Copy local options only. Never use an arbitrary URL, icon, header, file or dialer.
    Json out = {{"name", group.at("name")}, {"type", group.at("type")}, {"proxies", std::move(members)}};
    for (auto key : {"disable-udp", "hidden"})
        if (group.contains(key))
            out[key] = flag(group, key);
    if (group.at("type") == "select")
        return out;
    out["url"] = "https://www.gstatic.com/generate_204";
    out["lazy"] = true;
    out["timeout"] = number(group, "timeout", 5000, 1000, 30000);
    out["interval"] = number(group, "interval", 300, 60, 86400);
    if (group.contains("max-failed-times"))
        out["max-failed-times"] = number(group, "max-failed-times", 5, 1, 100);
    if (group.at("type") == "url-test")
        out["tolerance"] = number(group, "tolerance", 50, 0, 10000);
    if (group.at("type") == "load-balance" && group.contains("strategy")) {
        const auto strategy = option(group, "strategy");
        if (strategy != "consistent-hashing" && strategy != "round-robin" && strategy != "sticky-sessions")
            throw std::runtime_error("不支持负载均衡策略" + diagnosticName(strategy));
        out["strategy"] = strategy;
    }
    return out;
}
} // namespace

Json inlineGroups(const Json& groups, const Json& leaves, std::set<string>& targets, const Json& providers) {
    if (!groups.is_array() || groups.empty() || groups.size() > 256)
        throw std::runtime_error("代理组列表应包含 1 到 256 个代理组");
    Members members(leaves, providers);
    std::map<string, size_t> index;
    bool selectable = false;
    // Register every group before resolving references, including forward edges.
    for (size_t pos = 0; pos < groups.size(); ++pos) {
        const auto& group = groups[pos];
        if (!group.is_object() || !group.contains("name") || !group.at("name").is_string())
            throw std::runtime_error("第 " + std::to_string(pos + 1) + " 个代理组缺少有效的名称");
        const auto& name = group.at("name").get_ref<const string&>();
        if (name.empty() || name.size() > 800 || name == "." || name == ".." || name.front() == ' ' ||
            name.back() == ' ' || name.find_first_of(",\\") != string::npos || name.find("://") != string::npos ||
            std::any_of(name.begin(), name.end(), [](unsigned char c) { return c < 32 || c == 127; }))
            throw std::runtime_error(location(pos, name) + " 名称无效");
        if (name == "GLOBAL" || !targets.insert(name).second)
            throw std::runtime_error(location(pos, name) + " 与节点、保留名称或其他代理组重名");
        if (!group.contains("type") || !group.at("type").is_string())
            throw std::runtime_error(location(pos, name) + " 缺少有效的类型");
        const auto& type = group.at("type").get_ref<const string&>();
        if (type == "select" || type == "url-test")
            selectable = true;
        else if (type != "fallback" && type != "load-balance")
            throw std::runtime_error(location(pos, name) + " 不支持类型" + diagnosticName(type));
        index.emplace(name, pos);
        members.types.emplace(name, adapterType(type));
    }
    Json output = Json::array();
    for (const auto& group : groups) {
        try {
            output.push_back(sanitize(group, members.expand(group, targets, index)));
        } catch (const std::runtime_error& e) {
            throw std::runtime_error(location(output.size(), group.at("name").get<string>()) + " " + e.what());
        }
    }

    // Remember subtree heights, so a previously visited shared group cannot evade the depth limit.
    std::vector<int> height(output.size());
    auto visit = [&](auto&& self, size_t pos) -> int {
        if (height[pos] > 0)
            return height[pos];
        height[pos] = -1;
        int depth = 1;
        for (const auto& node : output.at(pos).at("proxies")) {
            const auto& name = node.get_ref<const string&>();
            const auto it = index.find(name);
            if (it == index.end())
                continue;
            if (height[it->second] < 0)
                throw std::runtime_error(location(pos, output.at(pos).at("name").get<string>()) + " 与代理组" +
                                         diagnosticName(name) + " 形成循环引用");
            depth = std::max(depth, 1 + self(self, it->second));
            if (depth > 32)
                throw std::runtime_error(location(pos, output.at(pos).at("name").get<string>()) + " 引用" +
                                         diagnosticName(name) + " 后超过 32 层");
        }
        return height[pos] = depth;
    };
    for (size_t i = 0; i < output.size(); ++i)
        visit(visit, i);

    // The controller needs an editable selector. Keep automatic groups intact and
    // keep this synthetic name out of targets so a broken rule cannot bind to it.
    if (!selectable) {
        string name = "自动分组";
        for (int suffix = 2; targets.contains(name); ++suffix)
            name = "自动分组-" + std::to_string(suffix);
        output.push_back(
            {{"name", name}, {"type", "select"}, {"proxies", Json::array({output.at(0).at("name")})}});
    }
    return output;
}

void filterAutomaticGroups(Json& groups, const std::set<string>& excluded, const Json& leaves) {
    if (excluded.empty())
        return;
    static const std::set<string> builtins = {"DIRECT",    "REJECT",     "REJECT-DROP", "PASS",
                                              "PASS-RULE", "COMPATIBLE", "GLOBAL"};
    std::map<string, size_t> index;
    std::set<string> taken;
    for (const auto& leaf : leaves)
        taken.insert(leaf.at("name").get<string>());
    for (size_t i = 0; i < groups.size(); ++i) {
        const auto& group = groups.at(i);
        const auto& name = group.at("name").get_ref<const string&>();
        index.emplace(name, i);
        taken.insert(name);
        for (const auto& entry : group.at("proxies"))
            taken.insert(entry.get_ref<const string&>());
    }

    // A selector can be shared by a rule, a manual parent and several automatic
    // groups. Only automatic paths use the restricted copy. The graph has already
    // passed cycle/depth checks; memoizing also keeps shared subgraphs linear.
    struct Path {
        string name;
        bool hasNode = false;
    };
    std::map<size_t, Path> paths;
    auto result = groups;
    auto project = [&](auto&& self, size_t pos) -> const Path& {
        if (auto it = paths.find(pos); it != paths.end())
            return it->second;
        const auto& group = groups.at(pos);
        const auto& name = group.at("name").get_ref<const string&>();
        const auto& original = group.at("proxies");
        auto& path = paths[pos];
        path.name = name;
        auto members = Json::array();
        for (const auto& entry : original) {
            const auto& target = entry.get_ref<const string&>();
            if (auto it = index.find(target); it != index.end()) {
                const auto& nested = self(self, it->second);
                if (!nested.name.empty())
                    members.push_back(nested.name);
                path.hasNode |= nested.hasNode;
            } else if (!excluded.contains(target)) {
                members.push_back(entry);
                path.hasNode |= !builtins.contains(target);
            }
        }
        if (members == original)
            return path;
        const bool manual = group.at("type") == "select";
        if (!path.hasNode) {
            // DIRECT, COMPATIBLE, REJECT and other policies are not replacement
            // nodes. Drop an empty manual branch only on its automatic path.
            if (!manual)
                throw std::runtime_error("自动代理组" + diagnosticName(name) + " 没有可用节点，请调整排除关键词");
            path.name.clear();
        } else if (manual) {
            const auto label = "自动候选 · " + (name.size() <= 160 ? name : "组 " + std::to_string(pos + 1));
            path.name = label;
            for (int suffix = 2; !taken.insert(path.name).second; ++suffix)
                path.name = label + "-" + std::to_string(suffix);
            auto copy = group;
            copy["name"] = path.name;
            copy["hidden"] = true;
            copy["proxies"] = std::move(members);
            result.push_back(std::move(copy));
        } else {
            result.at(pos)["proxies"] = std::move(members);
        }
        return path;
    };
    for (size_t pos = 0; pos < groups.size(); ++pos)
        if (groups.at(pos).at("type") != "select")
            project(project, pos);
    // Leave the original graph intact if even one automatic group cannot be used.
    groups.swap(result);
}

void filterDirectTargets(Json& groups) {
    for (auto& group : groups) {
        auto& members = group.at("proxies");
        auto safe = Json::array();
        for (const auto& member : members)
            if (!directTarget(member.get<std::string>()))
                safe.push_back(member);
        if (safe.empty())
            safe.push_back("REJECT");
        members = std::move(safe);
    }
}

void proxyOnly(Json& config, const std::vector<string>& selectors, const string& active, const string& landing) {
    auto& groups = config.at("proxy-groups");
    filterDirectTargets(groups);
    auto choices = Json::array();
    choices.push_back(landing.empty() ? active : landing);
    if (landing.empty())
        for (const auto& name : selectors)
            if (name != active)
                choices.push_back(name);
    groups.push_back({{"name", "GLOBAL"}, {"type", "select"}, {"proxies", choices}, {"hidden", true}});
    config["mode"] = "global";
    config["rules"] = {"MATCH,GLOBAL"};
    config.erase("rule-providers");
    config.erase("sub-rules");

    auto& dns = config["dns"];
    dns["enable"] = true;
    dns["listen"] = "";
    if (!dns.contains("proxy-server-nameserver"))
        dns["proxy-server-nameserver"] = {"1.1.1.1", "8.8.8.8"};
    dns["default-nameserver"] = {"1.1.1.1", "8.8.8.8"};
    // Use the proxy for destination lookups; only the node's bootstrap resolver
    // needs to reach the underlying network to establish a tunnel.
    dns["nameserver"] = {"https://1.1.1.1/dns-query#GLOBAL", "https://8.8.8.8/dns-query#GLOBAL"};
}
} // namespace ml
