#include "routing.hpp"
#include "groups.hpp"

#include <algorithm>
#include <charconv>
#include <map>
#include <set>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace ml {
namespace {
using Json = nlohmann::json;
using std::string;
using std::string_view;
using std::to_string;

[[noreturn]] void fail(const string& reason) {
    throw std::runtime_error(reason);
}

string trim(string_view s) {
    size_t first = s.find_first_not_of(" \t");
    if (first == string_view::npos)
        return {};
    return string(s.substr(first, s.find_last_not_of(" \t") - first + 1));
}

bool validText(const string& text, size_t limit = 4096) {
    return !text.empty() && text.size() <= limit &&
           std::none_of(text.begin(), text.end(), [](unsigned char c) { return c < 32 || c == 127; });
}

string ruleType(const string& text) {
    auto type = trim(string_view(text).substr(0, text.find(',')));
    for (auto& c : type)
        if (c >= 'a' && c <= 'z')
            c -= 'a' - 'A';
    return type;
}

string typeLabel(const string& type) {
    if (type.empty() || type.size() > 24 ||
        type.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_") != string::npos)
        return "未知类型";
    if (type.find("TOKEN") != string::npos || type.find("SECRET") != string::npos ||
        type.find("PASSWORD") != string::npos)
        return "已隐藏类型";
    return type;
}

string position(size_t i, const string& type) {
    return "第 " + to_string(i + 1) + " 条规则（" + typeLabel(type) + "）";
}

// Logic and regex payloads can contain commas. Take the policy and optional flags
// from the right for those types. Ordinary rules have one payload field.
struct Parts {
    string type, payload, target, params;
    explicit Parts(const string& text, bool policy) {
        type = ruleType(text);
        const auto comma = text.find(',');
        if (comma == string::npos)
            fail("缺少匹配条件或目标");
        string_view rest(text);
        rest.remove_prefix(comma + 1);
        if (type == "MATCH" || type == "FINAL") {
            if (!policy || rest.find(',') != string_view::npos || (target = trim(rest)).empty())
                fail("应只填写一个目标");
            return;
        }
        const bool compound = type == "AND" || type == "OR" || type == "NOT" || type == "SUB-RULE";
        const bool regex = type.ends_with("-REGEX");
        bool noResolve = false, src = false;
        if (!compound && !regex) {
            for (;;) {
                auto last = rest.rfind(',');
                if (last == string_view::npos || (policy && rest.find(',') == last))
                    break;
                auto param = trim(rest.substr(last + 1));
                if (param == "no-resolve" && !noResolve)
                    noResolve = true;
                else if (param == "src" && !src)
                    src = true;
                else
                    fail("参数无效或字段过多，请检查 no-resolve 和 src");
                params = "," + param + params;
                rest = rest.substr(0, last);
            }
        }
        if (policy) {
            const auto last = rest.rfind(',');
            if (last == string_view::npos || (target = trim(rest.substr(last + 1))).empty())
                fail("缺少目标代理组或节点");
            rest = rest.substr(0, last);
        }
        payload = trim(rest);
        if (payload.empty())
            fail("缺少匹配条件");
    }
    string text() const {
        if (type == "MATCH" || type == "FINAL")
            return "MATCH," + target;
        return type + "," + payload + (target.empty() ? "" : "," + target) + params;
    }
};

class Rules {
    const Json& overlay;
    const std::set<string>& targets;
    Json& config;
    size_t total = 0;
    std::map<string, std::vector<std::pair<string, size_t>>> edges;

    void ruleSet(const string& name) {
        if (config.contains("rule-providers") && config.at("rule-providers").contains(name))
            return;
        string context = "规则集" + diagnosticName(name);
        if (!overlay.contains("rule-providers") || !overlay.at("rule-providers").contains(name))
            fail("找不到" + context);
        const auto& provider = overlay.at("rule-providers").at(name);
        if (!provider.is_object() || !provider.contains("type") || provider.at("type") != "inline")
            fail(context + " 依赖外部文件或下载，仅支持 inline 内嵌规则集");
        if (!validText(name, 256) || name.find_first_of("/\\") != string::npos || name == "." || name == "..")
            fail(context + " 名称无效");
        if (provider.contains("path") || provider.contains("url") || provider.contains("headers") ||
            provider.contains("header") || provider.contains("proxy"))
            fail(context + " 含外部来源或请求设置");
        if (!provider.contains("behavior") ||
            (provider.at("behavior") != "domain" && provider.at("behavior") != "ipcidr" &&
             provider.at("behavior") != "classical"))
            fail(context + " 的 behavior 应为 domain、ipcidr 或 classical");
        if (!provider.contains("payload") || !provider.at("payload").is_array() || provider.at("payload").empty())
            fail(context + " 缺少有效的 payload 列表");
        const auto& behavior = provider.at("behavior");
        Json payload = Json::array();
        for (const auto& entry : provider.at("payload")) {
            try {
                if (++total > 100000)
                    fail("分流条目总数超过 100000");
                if (!entry.is_string() || !validText(entry.get_ref<const string&>()))
                    fail("内容为空、过长或含控制字符");
                auto item = trim(entry.get_ref<const string&>());
                if (item.empty() || item.find("://") != string::npos)
                    fail("内容为空或含链接");
                if (behavior == "classical") {
                    Parts part(item, false);
                    condition(part, 0, true);
                    item = part.text();
                } else if (item.find_first_of(" ,\\") != string::npos) {
                    fail("域名或网段格式无效");
                }
                payload.push_back(std::move(item));
            } catch (const std::runtime_error& e) {
                fail(context + " 第 " + to_string(payload.size() + 1) + " 项" + e.what());
            }
        }
        config["rule-providers"][name] = {
            {"type", "inline"}, {"behavior", behavior}, {"payload", std::move(payload)}};
    }

    // Split only direct child predicates. The core is the final authority for regex
    // and matcher syntax. We must inspect nested dependencies before invoking it.
    void logic(Parts& p, unsigned depth, bool classical) {
        const bool sub = p.type == "SUB-RULE";
        const auto& text = p.payload;
        if (text.size() < 3 || text.front() != '(' || text.back() != ')')
            fail("逻辑条件缺少括号");
        string result;
        size_t pos = sub ? 0 : 1, end = text.size() - pos;
        unsigned count = 0;
        while (pos < end) {
            if (text[pos] != '(')
                fail("子条件需要用括号包围");
            size_t start = ++pos;
            unsigned level = 1;
            for (; pos < end; ++pos) {
                if (text[pos] == '(')
                    ++level;
                if (text[pos] == ')' && --level == 0)
                    break;
            }
            if (pos == end)
                fail("子条件括号不匹配");
            Parts child(text.substr(start, pos - start), false);
            try {
                condition(child, depth + 1, classical);
            } catch (const std::runtime_error& e) {
                fail("子条件 " + typeLabel(child.type) + " " + e.what());
            }
            if (count++)
                result += ",";
            result += "(" + child.text() + ")";
            ++pos;
            while (pos < end && text[pos] == ' ')
                ++pos;
            if (pos < end) {
                if (text[pos++] != ',')
                    fail("子条件之间缺少逗号");
                while (pos < end && text[pos] == ' ')
                    ++pos;
                if (pos == end)
                    fail("末尾多出逗号");
            }
        }
        if (count == 0 || ((p.type == "NOT" || sub) && count != 1))
            fail("子条件数量不正确");
        p.payload = sub ? result : "(" + result + ")";
    }

    void condition(Parts& p, unsigned depth, bool classical) {
        if (depth > 16)
            fail("逻辑规则嵌套超过 16 层");
        const auto& type = p.type;
        if (type == "AND" || type == "OR" || type == "NOT" || type == "SUB-RULE") {
            if (type == "SUB-RULE" && (depth || classical))
                fail("此处不能嵌入 SUB-RULE");
            logic(p, depth, classical);
            return;
        }
        if (type == "RULE-SET") {
            if (classical)
                fail("内嵌规则集中不能再引用规则集");
            ruleSet(p.payload);
            return;
        }
        if (type == "IP-ASN" || type == "SRC-IP-ASN")
            fail("需要安装包未提供的 ASN 数据库，已阻止自动下载");
        static const std::set<string> allowed = {"DOMAIN",
                                                 "DOMAIN-SUFFIX",
                                                 "DOMAIN-KEYWORD",
                                                 "DOMAIN-REGEX",
                                                 "DOMAIN-WILDCARD",
                                                 "IP-CIDR",
                                                 "IP-CIDR6",
                                                 "SRC-IP-CIDR",
                                                 "IP-SUFFIX",
                                                 "SRC-IP-SUFFIX",
                                                 "GEOIP",
                                                 "SRC-GEOIP",
                                                 "GEOSITE",
                                                 "SRC-PORT",
                                                 "DST-PORT",
                                                 "IN-PORT",
                                                 "PROCESS-NAME",
                                                 "PROCESS-PATH",
                                                 "PROCESS-NAME-REGEX",
                                                 "PROCESS-PATH-REGEX",
                                                 "PROCESS-NAME-WILDCARD",
                                                 "PROCESS-PATH-WILDCARD",
                                                 "NETWORK",
                                                 "UID",
                                                 "DSCP",
                                                 "IN-TYPE",
                                                 "IN-USER",
                                                 "IN-NAME",
                                                 "REMATCH-NAME"};
        if (!allowed.contains(type))
            fail("当前版本不支持此规则类型");
        if (p.payload.find("://") != string::npos)
            fail("匹配条件不能是链接");
        if (type == "GEOIP" || type == "SRC-GEOIP" || type == "GEOSITE") {
            if (p.payload.size() > 128 ||
                p.payload.find_first_not_of(
                    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_.!@") != string::npos)
                fail("地理分类名称无效");
            if (type == "GEOSITE")
                geo.sites = true;
            else
                geo.country = true;
        }
    }

    Json compileList(const Json& list, const string& scope = {}) {
        if (!list.is_array())
            fail("rules 应为规则列表");
        Json result = Json::array();
        for (const auto& rule : list) {
            string type;
            string policy;
            try {
                if (++total > 100000)
                    fail("分流条目总数超过 100000");
                if (!rule.is_string() || !validText(rule.get_ref<const string&>()))
                    fail("内容为空、过长、含控制字符或不是文本");
                const auto& text = rule.get_ref<const string&>();
                type = ruleType(text);
                Parts p(text, true);
                if (type == "SUB-RULE") {
                    if (!overlay.contains("sub-rules") || !overlay.at("sub-rules").contains(p.target))
                        fail("找不到子规则" + diagnosticName(p.target));
                    if (!scope.empty())
                        edges[scope].emplace_back(p.target, result.size());
                } else if (!targets.contains(p.target)) {
                    fail("找不到代理组或节点" + diagnosticName(p.target));
                }
                policy = "目标" + diagnosticName(p.target) + "，";
                if (type != "MATCH" && type != "FINAL")
                    condition(p, 0, false);
                result.push_back(p.text());
            } catch (const std::runtime_error& e) {
                const string group = scope.empty() ? "" : "子规则" + diagnosticName(scope) + "中";
                fail(group + position(result.size(), type) + " " + policy + e.what());
            }
        }
        return result;
    }

    void subRules() {
        const auto& sub = overlay.at("sub-rules");
        if (!sub.is_object() || sub.size() > 256)
            fail("sub-rules 应为最多包含 256 个子规则组的对象");
        for (const auto& [name, list] : sub.items()) {
            if (!validText(name, 256) || name.find_first_of(",[]\"\\") != string::npos ||
                name.find("://") != string::npos || !list.is_array() || list.empty())
                fail("子规则" + diagnosticName(name) + " 名称无效或缺少规则列表");
            config["sub-rules"][name] = compileList(list, name);
        }
        // Bound the actual path count, including shared branches. The bundled core
        // recursively walks every path when checking sub-rule references.
        size_t walks = 0;
        std::set<string> active;
        auto visit = [&](auto&& self, const string& name) -> void {
            active.insert(name);
            for (const auto& [next, index] : edges[name]) {
                if (active.contains(next) || active.size() >= 16 || ++walks > 100000)
                    fail("子规则" + diagnosticName(name) + "中" + position(index, "SUB-RULE") + " 引用" +
                         diagnosticName(next) + (active.contains(next) ? " 形成循环" : " 超过嵌套或引用上限"));
                self(self, next);
            }
            active.erase(name);
        };
        for (const auto& [name, list] : sub.items())
            visit(visit, name);
    }

  public:
    Geography geo;
    Rules(const Json& source, const std::set<string>& outbounds, Json& dest)
        : overlay(source), targets(outbounds), config(dest) {}

    void apply(const string& first) {
        if (overlay.contains("rule-providers") &&
            (!overlay.at("rule-providers").is_object() || overlay.at("rule-providers").size() > 256))
            fail("rule-providers 应为最多包含 256 个规则集的对象");
        if (overlay.contains("sub-rules"))
            subRules();
        if (overlay.contains("rules"))
            config["rules"] = compileList(overlay.at("rules"));
        if (!overlay.contains("rules") || config.at("rules").empty())
            config["rules"] = Json::array({"MATCH," + first});
    }
};

[[noreturn]] void reject(const string& detail) {
    fail("订阅分流加载失败，" + detail);
}

size_t reportIndex(string_view text, string_view prefix) {
    if (!text.starts_with(prefix))
        return string::npos;
    text.remove_prefix(prefix.size());
    size_t index = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), index);
    if (error != std::errc{} || end == text.data() + text.size() || *end != ']')
        return string::npos;
    return index;
}

void reportRule(const Json& list, size_t index, const string& scope = {}) {
    if (index >= list.size())
        return;
    const Parts parts(list.at(index).get_ref<const string&>(), true);
    auto hint = "请检查匹配条件和参数";
    if (parts.type.ends_with("-REGEX"))
        hint = "请检查正则表达式";
    else if (parts.type.find("CIDR") != string::npos)
        hint = "请检查 IP 地址和前缀长度";
    else if (parts.type == "GEOSITE" || parts.type.ends_with("GEOIP"))
        hint = "请检查地理分类与本地数据库";
    reject(scope + position(index, parts.type) + " 目标" + diagnosticName(parts.target) + " 未通过内核校验，" +
           hint);
}

string providerReference(const Json& config, const string& name) {
    const string reference = "RULE-SET," + name;
    auto locate = [&](const Json& list) -> string {
        for (size_t i = 0; i < list.size(); ++i) {
            const auto& text = list.at(i).get_ref<const string&>();
            if (!text.starts_with(reference + ",") && text.find("(" + reference + ")") == string::npos &&
                text.find("(" + reference + ",") == string::npos)
                continue;
            const Parts parts(text, true);
            return position(i, parts.type) + " 目标" + diagnosticName(parts.target) + "，";
        }
        return {};
    };
    auto root = locate(config.at("rules"));
    if (!root.empty())
        return root;
    if (config.contains("sub-rules")) {
        for (const auto& [scope, list] : config.at("sub-rules").items()) {
            auto location = locate(list);
            if (!location.empty())
                return "子规则" + diagnosticName(scope) + "中" + location;
        }
    }
    return {};
}

void reportProvider(const Json& config, string_view message) {
    if (!config.contains("rule-providers"))
        return;
    string_view behavior;
    if (message.starts_with("parse classical rule ["))
        behavior = "classical";
    else if (message.starts_with("invalid Ipcidr:"))
        behavior = "ipcidr";
    else if (message.starts_with("skip invalid domain from rule provider"))
        behavior = "domain";
    else
        return;
    for (const auto& [name, provider] : config.at("rule-providers").items()) {
        if (provider.at("behavior").get_ref<const string&>() != behavior)
            continue;
        size_t i = 0;
        for (const auto& item : provider.at("payload")) {
            ++i;
            auto value = item.dump();
            auto token = value.substr(1, value.size() - 2);
            const auto mark = behavior == "domain" ? "\\\"" + token + "\\\"" : "[" + token + "]";
            if (message.find(mark) != string_view::npos) {
                reject(providerReference(config, name) + "规则集" + diagnosticName(name) + " 第 " + to_string(i) +
                       " 项未通过内核校验，已停止加载以避免遗漏规则");
            }
        }
    }
    reject("内嵌 RULE-SET 含无效条目，已停止加载以避免遗漏规则");
}
} // namespace

void redirectMain(Json& config, const string& primary, const string& landing) {
    // Rewrite resolved rule targets, never regex payloads, the names of sub-rules,
    // or the source subscription. Explicit DIRECT/REJECT and other groups stay intact.
    auto rewrite = [&](Json& list) {
        for (auto& line : list) {
            Parts p(line.get_ref<const string&>(), true);
            if (p.type != "SUB-RULE" && p.target == primary) {
                p.target = landing;
                line = p.text();
            }
        }
    };
    rewrite(config.at("rules"));
    if (config.contains("sub-rules"))
        for (auto& list : config.at("sub-rules"))
            rewrite(list);
}

Geography routing(Json& config, const Json& overlay) {
    if (overlay.is_null() || (overlay.is_object() && overlay.empty()))
        return {};
    try {
        if (!overlay.is_object())
            fail("分流配置应为对象");
        static const std::set<string> sections = {"proxy-groups",   "rules",     "inline-providers",
                                                  "rule-providers", "sub-rules", "routing-error"};
        for (const auto& [key, value] : overlay.items())
            if (!sections.contains(key))
                fail("分流配置含不支持的字段");
        std::set<string> targets = {"DIRECT", "REJECT", "REJECT-DROP", "PASS", "PASS-RULE", "COMPATIBLE"};
        for (const auto& node : config.at("proxies"))
            targets.insert(node.at("name").get<string>());
        const auto groups = overlay.find("proxy-groups");
        if (groups != overlay.end() && (!groups->is_array() || !groups->empty())) {
            const auto providers = overlay.find("inline-providers");
            config["proxy-groups"] = providers == overlay.end()
                                         ? inlineGroups(*groups, config.at("proxies"), targets)
                                         : inlineGroups(*groups, config.at("proxies"), targets, *providers);
        }
        if (overlay.contains("routing-error"))
            fail(overlay.at("routing-error").get<string>());
        const auto first = config.at("proxy-groups").at(0).at("name").get<string>();
        targets.insert(first);
        targets.insert("GLOBAL");
        Rules rules(overlay, targets, config);
        rules.apply(first);
        return rules.geo;
    } catch (const Json::exception&) {
        reject("规则或代理组字段格式错误");
    } catch (const std::runtime_error& e) {
        reject(e.what());
    }
}

void checkRoutingReport(const Json& config, const string& report, bool failed) {
    // Use only fixed log tags and bounded indices. The core can echo credentials
    // or arbitrary provider text. Never log or display its messages verbatim.
    for (size_t start = 0; start < report.size();) {
        size_t end = report.find('\n', start);
        string_view line = string_view(report).substr(start, end - start);
        start = end == string::npos ? report.size() : end + 1;
        const auto marker = line.find(" msg=\"");
        if (marker == string_view::npos)
            continue;
        auto message = line.substr(marker + 6);
        if (line.substr(0, marker).find("level=warning") != string_view::npos)
            reportProvider(config, message);
        if (!failed || line.substr(0, marker).find("level=error") == string_view::npos)
            continue;
        if (message.starts_with("rules[")) {
            reportRule(config.at("rules"), reportIndex(message, "rules["));
            reject("分流规则未通过内核校验");
        }
        if (message.starts_with("sub-rules[") && config.contains("sub-rules")) {
            for (const auto& [name, list] : config.at("sub-rules").items())
                reportRule(list, reportIndex(message, "sub-rules[" + name + "]["),
                           "子规则" + diagnosticName(name) + "中");
            reject("子规则未通过内核校验");
        }
        if (message.starts_with("proxy group[")) {
            auto index = reportIndex(message, "proxy group[");
            const auto& groups = config.at("proxy-groups");
            if (index < groups.size())
                reject("第 " + to_string(index + 1) + " 个代理组" +
                       diagnosticName(groups.at(index).at("name").get<string>()) + " 未通过内核校验");
            reject("代理组未通过内核校验");
        }
        if (message.starts_with("rule provider") || message.starts_with("rule-provider"))
            reject("内嵌规则集未通过内核校验");
    }
}
} // namespace ml
