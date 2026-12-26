#include "window.hpp"
#include "groups.hpp"
#include "preferences.hpp"
#include "service_mode.hpp"
#include "node_health.hpp"
#include <winsock2.h>
#include <iphlpapi.h>
#include <tuple>
using namespace ui;
using std::string;
namespace {
QString q(const string& v) {
    return QString::fromStdString(v);
}
QString q(const std::wstring& v) {
    return QString::fromStdWString(v);
}
QStringList strings(const std::vector<string>& names) {
    QStringList result;
    for (const auto& name : names)
        result.append(q(name));
    return result;
}
// Ignore the app's own TUN and temporary IP leases. The network GUID and
// gateway are used only to separate samples, never included in diagnostics.
QString physicalLink() {
    ULONG bytes = 16384;
    std::vector<BYTE> storage(bytes);
    for (int attempt = 0; attempt < 3; ++attempt) {
        auto first = reinterpret_cast<PIP_ADAPTER_ADDRESSES>(storage.data());
        const auto code = GetAdaptersAddresses(AF_UNSPEC, GAA_FLAG_INCLUDE_GATEWAYS | GAA_FLAG_SKIP_ANYCAST |
            GAA_FLAG_SKIP_DNS_SERVER | GAA_FLAG_SKIP_MULTICAST, nullptr, first, &bytes);
        if (code == ERROR_BUFFER_OVERFLOW) {
            storage.resize(bytes);
            continue;
        }
        if (code != NO_ERROR)
            return code == ERROR_NO_DATA ? "offline" : "unknown";
        auto* best = static_cast<PIP_ADAPTER_ADDRESSES>(nullptr);
        for (auto* a = first; a; a = a->Next) {
            if (a->OperStatus != IfOperStatusUp || a->IfType == IF_TYPE_SOFTWARE_LOOPBACK ||
                a->IfType == IF_TYPE_TUNNEL || !a->FirstGatewayAddress ||
                (a->FriendlyName && wcscmp(a->FriendlyName, L"MaoLink") == 0))
                continue;
            if (!best || a->Ipv4Metric < best->Ipv4Metric)
                best = a;
        }
        if (!best)
            return "offline";
        const auto& address = best->FirstGatewayAddress->Address;
        QByteArray id(reinterpret_cast<const char*>(&best->NetworkGuid), sizeof(GUID));
        id.append(best->AdapterName);
        if (address.lpSockaddr)
            id.append(reinterpret_cast<const char*>(address.lpSockaddr), address.iSockaddrLength);
        return q(ml::health::digest(id.toStdString()));
    }
    return "unknown";
}
void copyUsage(account::Result& dst, const account::Result& src) {
    dst.usageAt = src.usageAt;
    dst.resetAt = src.resetAt;
    dst.resetDays = src.resetDays;
    dst.used = src.used;
    dst.left = src.left;
    dst.quotaUsed = src.quotaUsed;
    dst.quotaTotal = src.quotaTotal;
    dst.quotaRemainingPercent = src.quotaRemainingPercent;
}
} // namespace

QString Window::profilePath() const {
    if (network && !testProfilePath.isEmpty())
        return testProfilePath;
    return local::dataDir() + "/profile.dpapi";
}
bool Window::loadProfile() {
    if (network && testProfilePath.isEmpty())
        return false;
    const auto before = profileState();
    try {
        bool missing = false;
        const auto stored = local::read(profilePath(), &missing);
        // Once a read has failed, a temporarily missing file is not a new installation.
        if (missing && !profileBlocked)
            return true;
        if (!stored.is_object() || stored.empty() ||
            (stored.contains("subscriptions") && !stored.at("subscriptions").is_array()))
            throw std::runtime_error("本机档案不完整");
        restoreProfile(stored);
        profileBlocked = false;
        return true;
    } catch (...) {
        profileBlocked = true;
        restoreProfile(before);
        log("无法读取本机档案，已暂停保存。请在订阅管理中重新读取。", Level::Error);
        return false;
    }
}
bool Window::save(const Json* newPolicy) {
    if (profileBlocked) {
        notify("本机档案尚未恢复，未保存更改。请在订阅管理中重新读取");
        return false;
    }
    rememberConnection();
    if (network && testProfilePath.isEmpty())
        return true;
    try {
        auto state = profileState();
        if (newPolicy)
            state["localPolicy"] = *newPolicy;
        local::write(profilePath(), state);
        return true;
    } catch (...) {
        notify("当前设置或会话未保存，请检查配置大小和本机数据目录权限");
        log("本机保存失败", Level::Error);
        return false;
    }
}
Window::Json Window::profileState() const {
    Json state = {{"base", base.toStdString()},
                  {"email", email.toStdString()},
                  {"token", data.token},
                  {"subscription", subscription.toStdString()},
                  {"account", accountSource},
                  {"accountProvider", loggedIn() ? std::string(ml::maomaoyun().id()) : std::string{}},
                  {"updated", updated},
                  {"yaml", data.files.yaml},
                  {"routing", data.routing},
                  {"original", data.original},
                  {"nodeDns", data.nodeDns},
                  {"source", data.source},
                  {"profileGen", data.profileGen},
                  {"mainGroup", data.mainGroup},
                  {"explicitChoice", explicitChoice},
                  {"selectionExpired", selectionExpired},
                  {"preview", data.preview},
                  {"skipped", data.skipped},
                  {"previewNames", data.previewNames},
                  {"issue", mx::narrow(data.issue)},
                  {"plan", mx::narrow(data.plan)},
                  {"expire", mx::narrow(data.expire)},
                  {"resetAt", mx::narrow(data.resetAt)},
                  {"resetDays", mx::narrow(data.resetDays)},
                  {"usageAt", data.usageAt},
                  {"used", mx::narrow(data.used)},
                  {"left", mx::narrow(data.left)},
                  {"quotaUsed", mx::narrow(data.quotaUsed)},
                  {"quotaTotal", mx::narrow(data.quotaTotal)},
                  {"quotaRemainingPercent", mx::narrow(data.quotaRemainingPercent)},
                  {"unifiedDelay", unifiedDelay},
                  {"probeLimit", probeLimit},
                  {"smartLevel", smartLevel},
                  {"mode", mode.toStdString()},
                  {"route", route.toStdString()},
                  {"port", port},
                  {"tray", closeBehavior == "tray"},
                  {"closeBehavior", closeBehavior.toStdString()},
                  {"terminalEnabled", terminalEnabled},
                  {"terminalShell", terminalShell},
                  {"autoLight", autoLight},
                  {"localPolicy", policy},
                  {"choice", choice.toStdString()},
                  {"group", groupName.toStdString()},
                  {"simple", simple},
                  {"auto", autoOn},
                  {"terms", terms.join("，").toStdString()},
                  {"resumeOnCrash", resumeOnCrash},
                  {"connectOnLogin", connectOnLogin},
                  {"allowLoginTun", allowLoginTun},
                  {"lastConnection", lastConnection}};
    auto list = Json::array();
    for (int i = 0; i < subscriptions.size(); ++i)
        list.push_back(subscriptions.at(i).state(i == activeSubscription));
    state["subscriptions"] = std::move(list);
    state["activeSubscription"] = activeSubscription;
    if (!accountSource && loggedIn() && !cachedAccount.archive.isEmpty())
        state["accountCache"] = cachedAccount.state(false);
    if (resumeOnCrash && connected() && !ending && !stopping && !lastConnection.empty())
        state["interrupted"] = lastConnection;
    return state;
}
void Window::restoreProfile(const Json& j) {
    if (j.empty())
        return;
    // A future or missing provider cannot claim a different provider's credentials.
    // Retain independent subscriptions even if an unavailable account was active.
    if (j.contains("accountProvider") &&
        (!j.at("accountProvider").is_string() ||
         (j.at("accountProvider") != "" && j.at("accountProvider") != string(ml::maomaoyun().id())) ||
         (j.at("accountProvider") == "" && j.value("token", "") != ""))) {
        auto localOnly = j;
        for (const auto* key : {"accountProvider", "accountCache", "base", "token", "email", "plan", "expire",
                                "resetAt", "resetDays", "usageAt",
                                "used", "left", "quotaUsed", "quotaTotal", "quotaRemainingPercent"})
            localOnly.erase(key);
        if (localOnly.value("account", false)) {
            for (const auto* key :
                 {"account",    "yaml",        "source",       "subscription",   "updated",      "nodeDns",
                  "original",   "routing",     "issue",        "preview",        "previewNames", "skipped",
                  "mainGroup",  "group",       "choice",       "explicitChoice", "auto",         "simple",
                  "profileGen", "interrupted", "allowLoginTun", "selectionExpired"})
                localOnly.erase(key);
            localOnly["lastConnection"] = Json::object();
            localOnly["activeSubscription"] = -1;
        }
        restoreProfile(localOnly);
        information = "此版本无法读取原账号来源，已恢复可用的独立订阅。";
        log(information, Level::Warning);
        return;
    }
    auto str = [&](const char* k) { return q(j.value(k, "")); };
    account::Result restored;
    if (!str("yaml").isEmpty()) {
        restored.files = mx::makeFiles(Json::parse(j.at("yaml").get<string>()).at("proxies"));
        if (!restored.files.count)
            throw std::runtime_error("无法读取已保存的配置");
    }
    restored.routing = j.value("routing", Json::object());
    restored.original = j.value("original", Json::object());
    account::recoverRouting(restored);
    restored.token = j.value("token", "");
    restored.source = j.value("source", "");
    restored.mainGroup = j.value("mainGroup", "");
    restored.profileGen = j.value("profileGen", std::int64_t{});
    explicitChoice = j.value("explicitChoice", false);
    selectionExpired = j.value("selectionExpired", false);
    restored.preview = j.value("preview", 0);
    restored.skipped = j.value("skipped", 0);
    restored.previewNames = j.value("previewNames", std::vector<string>{});
    restored.issue = str("issue").toStdWString();
    restored.plan = str("plan").toStdWString();
    restored.expire = str("expire").toStdWString();
    restored.resetAt = str("resetAt").toStdWString();
    restored.resetDays = str("resetDays").toStdWString();
    restored.usageAt = j.value("usageAt", std::int64_t{});
    restored.used = str("used").toStdWString();
    restored.left = str("left").toStdWString();
    restored.quotaUsed = str("quotaUsed").toStdWString();
    restored.quotaTotal = str("quotaTotal").toStdWString();
    restored.quotaRemainingPercent = str("quotaRemainingPercent").toStdWString();
    unifiedDelay = j.value("unifiedDelay", true);
    smartLevel = std::clamp(j.value("smartLevel", 1), 0, 2);
    int limit = j.value("probeLimit", 3);
    probeLimit = limit == 1 || limit == 5 ? limit : 3;
    terms = local::keywords(str("terms"));
    port = std::clamp(j.value("port", 10090), 1024, 65535);
    closeBehavior = "tray";
    autoLight = j.value("autoLight", false);
    resumeOnCrash = j.value("resumeOnCrash", false);
    connectOnLogin = j.value("connectOnLogin", true);
    allowLoginTun = connectOnLogin && j.value("allowLoginTun", false);
    lastConnection = j.value("lastConnection", Json::object());
    if (!lastConnection.is_object())
        lastConnection = Json::object();
    interrupted = j.value("interrupted", Json::object());
    if (!interrupted.is_object())
        interrupted = Json::object();
    if (QStringList{"minimize", "quit", "tray"}.contains(str("closeBehavior")))
        closeBehavior = str("closeBehavior");
    terminalEnabled = j.value("terminalEnabled", false);
    terminalShell = std::clamp(j.value("terminalShell", 0), 0, 2);
    policy = ml::normalizePolicy(j.value("localPolicy", Json::object()));
    simple = j.value("simple", false) && !restored.routing.empty();
    accountSource = j.value("account", false);
    if (accountSource && restored.source == "profile")
        restored.nodeDns = j.value("nodeDns", Json::object());
    autoOn = j.value("auto", false);
    updated = j.value("updated", qint64(0));
    if (QStringList{"rule", "global", "direct"}.contains(str("mode")))
        mode = str("mode");
    if (QStringList{"system", "tun", "local"}.contains(str("route")))
        route = str("route");
    base = str("base");
    email = str("email");
    choice = str("choice");
    groupName = str("group");
    subscription = str("subscription");
    data = std::move(restored);
    restoreSubscriptions(j);
    indexNodes();
    // Previous versions stored the chosen node without a separate successful-connection record.
    if (!j.contains("lastConnection") && !choice.isEmpty() && !groupName.isEmpty()) {
        bool automaticGroup = false;
        if (!simple && data.routing.contains("proxy-groups")) {
            for (const auto& g : data.routing.at("proxy-groups"))
                if (g.is_object() && g.contains("name") && g["name"] == groupName.toStdString() &&
                    g.contains("type"))
                    automaticGroup = g["type"] == "url-test";
        }
        lastConnection = connectionSnapshot(automaticGroup ? "URLTest" : "Selector",
                                            autoOn || (automaticGroup && !explicitChoice));
    }
}
void Window::indexNodes() {
    // A profile reload invalidates pending results, including results for a
    // new node that happens to reuse an old display name.
    if (remaining)
        cancelMeasure();
    if (explicitChoice)
        autoOn = false;
    routingError.clear();
    names.clear();
    types.clear();
    groups.clear();
    delays.clear();
    endpoints.clear();
    healthNodes.clear();
    healthUpdated.invalidate();
    reconfirm = false;
    autoInfo.clear();
    if (!ready()) {
        names = strings(data.previewNames);
        choice.clear();
        groupName.clear();
        explicitChoice = false;
        autoOn = false;
        return;
    }
    auto cfg = Json::parse(data.files.yaml);
    for (const auto& n : cfg.at("proxies")) {
        auto name = q(n.at("name").get<string>());
        names << name;
        auto type = q(n.at("type").get<string>());
        endpoints[name.toStdString()] = Json::array({n.at("type"), n.value("server", Json()), n.value("port", Json())});
        types[name] = type == "anytls" ? "AnyTLS" : type.toUpper();
    }
    const auto previous = groupName.toStdString();
    groupName = q(cfg.at("proxy-groups")[0].at("name").get<string>());
    if (!simple && data.routing.contains("proxy-groups")) {
        const auto& list = data.routing.at("proxy-groups");
        int score = 0;
        bool kernelSelection = false;
        for (const auto& g : list) {
            if (!g.is_object() || !g.contains("name") || !g["name"].is_string() || !g.contains("type"))
                continue;
            const auto& name = g["name"].get_ref<const string&>();
            int priority = (g["type"] == "select" ? 2 : g["type"] == "url-test" ? 1 : 0);
            if (priority && name == data.mainGroup)
                priority = 3;
            if (priority && name == previous)
                priority = 4;
            if (priority > score) {
                score = priority;
                groupName = q(name);
                kernelSelection = g["type"] == "url-test";
            }
        }
        // Profiles from older builds may have pinned a URLTest selector via
        // the client timer. Only explicit manual choices should remain pinned.
        if (kernelSelection && autoOn) {
            autoOn = explicitChoice = false;
            choice.clear();
        }
    }
    // Build the same selectable groups before the first core launch. A restored
    // subscription may only expose a subset of all its nodes in the chosen group.
    if (!simple && data.routing.contains("proxy-groups") && !data.routing.at("proxy-groups").empty()) {
        try {
            std::set<string> targets{"DIRECT", "REJECT", "REJECT-DROP", "PASS", "PASS-RULE", "COMPATIBLE"};
            for (const auto& node : cfg.at("proxies"))
                targets.insert(node.at("name").get<string>());
            auto expanded = ml::inlineGroups(data.routing.at("proxy-groups"), cfg.at("proxies"), targets,
                                             data.routing.value("inline-providers", Json::object()));
            ml::filterAutomaticGroups(expanded, excludedNames(terms), cfg.at("proxies"));
            if (!runtime.allowDirectFallback)
                ml::filterDirectTargets(expanded);
            const auto publicCount = data.routing.at("proxy-groups").size();
            for (size_t i = 0; i < expanded.size(); ++i) {
                const auto& g = expanded.at(i);
                if ((g.at("type") != "select" && g.at("type") != "url-test") ||
                    (i >= publicCount && g.value("hidden", false)))
                    continue;
                ml::Group group;
                group.name = g.at("name").get<string>();
                group.type = g.at("type") == "url-test" ? "URLTest" : "Selector";
                group.nodes = g.at("proxies").get<std::vector<string>>();
                group.now = group.nodes.front();
                if (explicitChoice && q(group.name) == groupName) {
                    const auto saved = choice.toStdString();
                    if (std::find(group.nodes.begin(), group.nodes.end(), saved) != group.nodes.end()) {
                        group.now = saved;
                        if (group.type == "URLTest")
                            group.fixed = saved;
                    }
                }
                groups.push_back(std::move(group));
            }
            if (!groups.empty() && std::none_of(groups.begin(), groups.end(),
                                                [this](const auto& g) { return q(g.name) == groupName; }))
                groupName = q(groups.front().name);
        } catch (...) {
            // The engine reports detailed routing diagnostics during validation.
            groups.clear();
        }
    }
    const bool groupChanged = !previous.empty() && previous != groupName.toStdString();
    const bool expanded = !groups.empty() || simple || !data.routing.contains("proxy-groups") ||
                          data.routing.at("proxy-groups").empty();
    const bool missingMember = expanded && !choice.isEmpty() && !displayed().contains(choice);
    const bool expiredNow = explicitChoice && (groupChanged || missingMember);
    if (selectionExpired || expiredNow) {
        // This state belongs to the source. Rebuilding the list, syncing again
        // or restarting the app must never promote the default to a new pin.
        selectionExpired = true;
        interrupted.clear();
        lastConnection.clear();
        autoOn = false;
        information = ui::caption("原节点已不在该组，请重新选择");
        if (expiredNow) {
            log(information, Level::Warning);
            notify(information);
        }
    }
    if (selectionExpired || groupChanged || missingMember) {
        choice.clear();
        explicitChoice = false;
    }
    if (autoOn && hasAutoGroup()) {
        autoOn = explicitChoice = false;
        choice.clear();
        // Prefer the subscription's automatic child so the parent still routes its rules.
        for (const auto& member : displayed()) {
            if (urlTest(member)) {
                choice = member;
                explicitChoice = true;
                return;
            }
        }
        QStringList automatic;
        for (const auto& group : groups)
            if (group.type == "URLTest")
                automatic << q(group.name);
        if (automatic.size() == 1)
            groupName = automatic.first();
    }
}
void Window::refreshRoutingChoices() {
    // A warm core's implicit selection belongs to the old policy. Rebuild
    // from the subscription before showing the next default or connecting.
    const auto previous = choice;
    if (!explicitChoice && !autoOn)
        choice.clear();
    indexNodes();
    if (choice != previous)
        save(); // Do not resurrect the old implicit choice after a restart.
    refreshTray();
}
QString Window::selected() const {
    if (!ready())
        return "等待同步可用配置";
    if (selectionExpired)
        return ui::caption("请选择节点");
    if (!choice.isEmpty())
        return choice;
    for (auto& g : groups)
        if (q(g.name) == groupName && !g.now.empty())
            return q(g.now);
    return names.value(0, "等待选择节点");
}
QStringList Window::displayed() const {
    for (auto& g : groups)
        if (q(g.name) == groupName)
            return strings(g.nodes);
    if (!simple && data.routing.contains("proxy-groups") && !data.routing.at("proxy-groups").empty())
        return {};
    return names;
}
QStringList Window::candidates(const QStringList& exclusions) const {
    QStringList result;
    for (const auto& n : displayed())
        if (types.contains(n) && !local::excluded(exclusions, n))
            result.append(n);
    return result;
}
std::set<string> Window::excludedNames(const QStringList& keywords) const {
    std::set<string> excluded;
    if (!keywords.isEmpty())
        for (const auto& name : names)
            if (types.contains(name) && local::excluded(keywords, name))
                excluded.insert(name.toStdString());
    return excluded;
}
bool Window::hasAutoGroup() const {
    return std::any_of(groups.begin(), groups.end(), [](const auto& g) { return g.type == "URLTest"; });
}
const ml::Group* Window::urlTest(const QString& name) const {
    for (const auto& group : groups)
        if (group.type == "URLTest" && q(group.name) == name)
            return &group;
    return nullptr;
}
void Window::accept(account::Result result, bool account, QString url, QString loginBase, QString loginEmail,
                    bool fromCache) {
    if (connected())
        return;
    if (!account) {
        if (!result.files.count) {
            notify(q(result.issue));
            return;
        }
        rememberSubscription();
        auto next = subscriptions;
        int index = -1;
        if (!url.isEmpty())
            for (int i = 0; i < next.size(); ++i)
                if (next.at(i).url == url)
                    index = i;
        const bool same = index >= 0 && index == activeSubscription;
        if (index < 0) {
            index = int(next.size());
            ml::Subscription item;
            item.name = url.isEmpty() ? QString("本地订阅 %1").arg(index + 1) : QUrl(url).host();
            item.url = url;
            next.append(item);
        }
        next[index].updated = QDateTime::currentMSecsSinceEpoch();
        applySubscription(std::move(next), index, std::move(result), same, true);
        return;
    }
    // A first import can still be inspected in single-group mode. Replacements
    // must pass validation before either the active or cached snapshot is lost.
    if (fromCache || !result.files.count || (!ready() && cachedAccount.archive.isEmpty())) {
        applyAccount(std::move(result), loginBase, loginEmail, fromCache);
        return;
    }
    // Match the routing mode that applyAccount will restore. A different login
    // must never inherit the previous account's opt-out from subscription rules.
    const bool sameAccount = loginBase.isEmpty() || (loggedIn() && loginBase == base && loginEmail == email);
    const bool flat = sameAccount &&
                      (accountSource ? simple : !cachedAccount.archive.isEmpty() && cachedAccount.simple);
    const auto testRoot = !network ? QString{} : testProfilePath.isEmpty() ? QDir::tempPath()
                                                                         : QFileInfo(testProfilePath).absolutePath();
    task([this, candidate = std::move(result), loginBase, loginEmail, core = chosenCore(), testRoot, flat,
          savedPort = port, exclusions = terms, unified = unifiedDelay, checkPolicy = policy, opts = runtime]() mutable {
        try {
            std::set<string> excluded;
            if (!flat && !exclusions.isEmpty() && candidate.routing.contains("proxy-groups")) {
                const auto cfg = Json::parse(candidate.files.yaml);
                for (const auto& node : cfg.at("proxies")) {
                    const auto& name = node.at("name").get_ref<const string&>();
                    if (local::excluded(exclusions, q(name)))
                        excluded.insert(name);
                }
            }
            ml::Engine verifier;
            if (!testRoot.isEmpty())
                verifier.setTestCoreHome(testRoot.toStdWString());
            verifier.setCore(core);
            verifier.start(candidate.files.yaml, savedPort, "rule", false, flat ? Json::object() : candidate.routing,
                           {}, true, excluded, unified, candidate.nodeDns, checkPolicy, candidate.mainGroup, true, opts);
        } catch (const std::exception&) {
            // Keep any rotated token and usage. A rejected candidate never
            // authorizes deleting the last working profile or its cached copy.
            candidate.files = {};
            candidate.clearedProfile = false;
            candidate.issue = L"新配置未通过内核校验，请检查分组、规则及内核设置后重新同步。";
        }
        return [this, result = std::move(candidate), loginBase, loginEmail]() mutable {
            applyAccount(std::move(result), loginBase, loginEmail, false);
        };
    });
}
void Window::applyAccount(account::Result result, QString loginBase, QString loginEmail, bool fromCache) {
    if (connected())
        return;
    const bool fresh = !loginBase.isEmpty();
    const bool sameLogin = fresh && loggedIn() && loginBase == base && loginEmail == email;
    if (fresh && !sameLogin && loggedIn() && !result.files.count &&
        ((accountSource && ready()) || !cachedAccount.archive.isEmpty())) {
        // Never attach another account's credentials to the retained snapshot.
        interrupted.clear();
        information = "未能取得新账号的可用配置，已保留原账号及其配置。" + q(result.issue);
        log(information, Level::Warning);
        render(Profile);
        notify(information);
        return;
    }
    const auto updateIdentity = [&] {
        auto fields = std::tie(data.token, data.plan, data.expire, data.resetAt, data.resetDays, data.usageAt,
                               data.used, data.left, data.quotaUsed,
                               data.quotaTotal, data.quotaRemainingPercent, base, email, cachedAccount);
        const auto previous = std::apply([](const auto&... values) { return std::make_tuple(values...); }, fields);
        data.token = result.token;
        data.plan = result.plan;
        data.expire = result.expire;
        copyUsage(data, result);
        if (fresh) {
            base = loginBase;
            email = loginEmail;
        }
        if ((fresh && !sameLogin) ||
            (result.clearedProfile && !result.profileFailed && !result.subscriptionFailed && !result.syncFailed))
            cachedAccount = {};
        if (save())
            return true;
        fields = previous;
        return false;
    };
    if (fresh && !accountSource && ready() && !result.files.count) {
        if (!updateIdentity())
            return;
        information = "登录成功，未取得标准节点，已保留手动导入的配置。" + q(result.issue);
        log(information, Level::Warning);
        render(Home);
        return;
    }
    if (!fresh || sameLogin) {
        if (result.plan.empty())
            result.plan = data.plan;
        if (result.expire.empty())
            result.expire = data.expire;
        if (!result.usageAt) {
            if (result.resetAt.empty())
                result.resetAt = data.resetAt;
            if (result.resetDays.empty())
                result.resetDays = data.resetDays;
            result.used = data.used;
            result.left = data.left;
            result.quotaUsed = data.quotaUsed;
            result.quotaRemainingPercent = data.quotaRemainingPercent;
            result.usageAt = data.usageAt;
        }
        if (result.quotaTotal.empty())
            result.quotaTotal = data.quotaTotal;
        // A successful appsync may rotate the token before the independent
        // profile download fails. Retry with the new token and keep the target.
        if (accountSource && !result.files.count && (result.profileFailed || result.subscriptionFailed) &&
            retryLoginSync()) {
            if (!updateIdentity()) {
                loginRetry.stop();
                interrupted.clear();
            }
            return;
        }
        if (!result.files.count && (ready() || !cachedAccount.archive.isEmpty()) &&
            (!accountSource || !result.clearedProfile || result.profileFailed || result.syncFailed ||
             result.subscriptionFailed)) {
            const bool cancelled = !interrupted.empty();
            interrupted.clear();
            if (!updateIdentity())
                return;
            information = (accountSource ? QString("本次配置不可用，当前显示上次同步的数据。")
                           : !ready()    ? QString("未收到可用的账号配置。")
                                         : QString("未收到可用的账号配置，保留手动导入的配置。")) +
                          q(result.issue);
            if (cancelled)
                information += " 已取消自动重连，请核对配置。";
            log(information, Level::Warning);
            render(fresh ? Profile : page);
            notify(information);
            return;
        }
    }
    rememberSubscription();
    // Commit the new account and its source as one operation. A full disk or a
    // locked profile must not leave the UI on a different login from the file.
    auto fields = std::tie(activeSubscription, cachedAccount, base, email, subscription, updated, accountSource,
                           choice, groupName, autoOn, explicitChoice, selectionExpired, simple, lastConnection, allowLoginTun);
    const auto previous = std::apply([](const auto&... values) { return std::make_tuple(values...); }, fields);
    activeSubscription = -1;
    if (fresh) {
        base = loginBase;
        email = loginEmail;
    }
    const bool sameSource = (!fresh || sameLogin) && accountSource;
    const bool unchanged = sameSource && running && engine.running() && ready() &&
                           data.files.yaml == result.files.yaml && data.mainGroup == result.mainGroup &&
                           data.routing == result.routing && data.nodeDns == result.nodeDns;
    if (!sameSource || !result.files.count) {
        if (!sameSource)
            selectionExpired = false;
        lastConnection.clear();
        allowLoginTun = false;
        choice.clear();
        explicitChoice = false;
        groupName.clear();
        autoOn = false;
        simple = false;
        if (!sameSource && (!fresh || sameLogin) && result.files.count && !cachedAccount.archive.isEmpty()) {
            groupName = cachedAccount.group;
            choice = cachedAccount.choice;
            explicitChoice = cachedAccount.pinned;
            selectionExpired = cachedAccount.selectionExpired;
            autoOn = cachedAccount.automatic;
            simple = cachedAccount.simple;
        }
    }
    // Losing the overlay does not change account identity. Keep the pin until
    // indexNodes can check its membership in the new list, regardless of order.
    if (result.routing.empty())
        simple = false;
    accountSource = true;
    subscription.clear();
    updated = fromCache ? cachedAccount.updated : result.files.count ? QDateTime::currentMSecsSinceEpoch() : 0;
    cachedAccount = {};
    auto oldData = std::exchange(data, std::move(result));
    if (!save()) {
        data = std::move(oldData);
        fields = previous;
        interrupted.clear();
        return;
    }
    information.clear();
    if (unchanged) {
        log("同步完成，节点和分流配置未变化，保留当前内核与测速记录");
        render(fresh ? Profile : page);
        return;
    }
    cancelMeasure();
    engine.stop();
    running = false;
    stats = {};
    history.clear();
    filter.clear();
    const bool alreadyExpired = selectionExpired;
    indexNodes();
    if (selectionExpired && !alreadyExpired)
        save(); // Replace the old pin in the newly committed snapshot.
    log(fromCache ? "已载入上次保存的账号配置"
                  : QString("账号同步完成，可用节点 %1 个，跳过 %2 条").arg(data.files.count).arg(data.skipped));
    render(fresh ? Home : page);
    if (sameSource && recoverConnection())
        return;
    interrupted.clear();
    if (fromCache || (quietLogin && !connectOnLogin))
        return;
    if (ready())
        launch(false);
    else
        notify(q(data.issue));
}
void Window::refreshUsage(bool manual) {
    if (ending || busy || usagePending || !accountActive() || page != Profile)
        return;
    // Usage shares the direct appsync transport and can rotate the account
    // token. Keep the last sample while startup is waiting for the guard.
    if (!manual && usageRefreshPaused())
        return;
    const auto now = QDateTime::currentMSecsSinceEpoch();
    if (!manual && (!isVisible() || isMinimized() || lightweight || now < nextUsage ||
                    (now >= data.usageAt && now - data.usageAt < 300000)))
        return;
    nextUsage = now + 300000;
    usagePending = true;
    task(
        [this, host = base.toStdWString(), token = data.token, manual] {
            auto result = account::usage(host, token, network);
            return [this, host, token, manual, result = std::move(result)] {
                usagePending = false;
                if (base.toStdWString() != host || data.token != token)
                    return;
                auto fields = std::tie(data.token, data.plan, data.expire, data.resetAt, data.resetDays, data.usageAt,
                                       data.used, data.left, data.quotaUsed, data.quotaTotal, data.quotaRemainingPercent);
                const auto previous = std::apply([](const auto&... values) { return std::make_tuple(values...); }, fields);
                data.token = result.token;
                if (!result.plan.empty())
                    data.plan = result.plan;
                if (!result.expire.empty())
                    data.expire = result.expire;
                if (result.usageAt) {
                    auto total = data.quotaTotal;
                    copyUsage(data, result);
                    if (data.quotaTotal.empty())
                        data.quotaTotal = total;
                }
                if (!save()) {
                    fields = previous;
                    return;
                }
                if (page == Profile && accountActive()) {
                    if (auto old = content->findChild<QWidget*>("accountPlan")) {
                        delete old->parentWidget()->layout()->replaceWidget(old, accountPlan());
                        old->hide();
                        old->deleteLater();
                    }
                    if (manual)
                        notify(result.usageAt ? "套餐用量已刷新" : "服务未返回新用量");
                }
            };
        },
        [this, manual](QString) {
            usagePending = false;
            if (manual)
                notify("刷新用量失败，已保留上次数据");
        }, false);
}
void Window::sync(bool startup) {
    if (!loggedIn() || connected())
        return;
    if (!startup)
        cancelStartupRecovery();
    if (usagePending) {
        notify("正在刷新用量，请稍后再同步");
        return;
    }
    const auto host = base.toStdWString();
    const auto token = data.token;
    task(
        [this, host, token] {
            auto r = ml::maomaoyun().sync(host, token, network);
            return [this, r = std::move(r)]() mutable { accept(std::move(r), true); };
        },
        [this](QString e) {
            if (retryLoginSync())
                return;
            information = "同步失败，已保留当前数据。" + e;
            if (!interrupted.empty())
                information += " 已取消自动重连。";
            interrupted.clear();
            log(information, Level::Warning);
            render(page);
            notify(information);
        });
}
void Window::exportFile(int which) {
    const QStringList suffix{"MaoLink.yaml", "MaoLink-links.txt", "MaoLink-base64.txt", "MaoLink-sing-box.json"};
    const QStringList filters{"Mihomo YAML (*.yaml *.yml)", "节点链接 (*.txt)", "Base64 订阅 (*.txt)",
                              "sing-box JSON (*.json)"};
    if (!ready() || which < 0 || which > 3)
        return;
    if (!confirm(this, "导出配置",
                 QString("将导出 %1 个节点，跳过 %2 条无效记录。文件包含明文或可还原的节点凭据，请勿分享。YAML 和 "
                         "JSON 使用独立的手动选择组与 MATCH 规则。")
                     .arg(data.files.count)
                     .arg(data.skipped)))
        return;
    const auto path = QFileDialog::getSaveFileName(this, "导出为新文件", QDir::home().filePath(suffix[which]),
                                                   filters[which], nullptr, QFileDialog::DontConfirmOverwrite);
    if (path.isEmpty())
        return;
    task([this, which, path] {
        if (which == 0)
            ml::Engine().check(data.files.yaml); // The exported format is Mihomo YAML.
        account::save(data.files, which, QDir::toNativeSeparators(path).toStdWString());
        return [this] {
            log("配置已另存为本地文件");
            notify("导出成功，请妥善保管文件");
        };
    });
}
void Window::logout() {
    if (profileBlocked) {
        notify("请先在订阅管理中重新读取本机档案");
        return;
    }
    if (loggedIn() && !accountSource) {
        if (busy || !confirm(this, "退出猫猫云", "将清除本机的账号、套餐信息和账号缓存。当前订阅和连接会保留。"))
            return;
        auto fields = std::tie(data.token, data.plan, data.expire, data.resetAt, data.resetDays, data.usageAt,
                               data.used, data.left, data.quotaUsed,
                               data.quotaTotal, data.quotaRemainingPercent, base, email, cachedAccount);
        const auto previous = std::apply([](const auto&... values) { return std::make_tuple(values...); }, fields);
        fields = decltype(previous){};
        if (!save()) {
            fields = previous;
            return;
        }
        information.clear();
        logs.clear();
        render(Profile);
        notify("已退出猫猫云");
        return;
    }
    if (!confirm(this, loggedIn() ? "退出登录" : "清除全部订阅",
                 loggedIn() ? (subscriptions.isEmpty()
                                   ? "将断开连接，清除账号、账号节点和本机规则。是否继续？"
                                   : "将断开连接并清除账号及账号节点，保留手动订阅和本机规则。是否继续？")
                            : "将断开连接并清除全部本地订阅、节点和规则。这不会删除导入的原始文件。是否继续？"))
        return;
    disconnectCore([this] {
        const auto before = profileState();
        if (!loggedIn())
            subscriptions.clear();
        else
            rememberSubscription();
        data = {};
        cachedAccount = {};
        base.clear();
        updated = 0;
        if (subscriptions.isEmpty()) {
            policy = ml::normalizePolicy({});
            terminalEnabled = false;
            terms.clear();
        }
        accountSource = false;
        autoOn = false;
        explicitChoice = false;
        selectionExpired = false;
        simple = false;
        subscription.clear();
        lastConnection.clear();
        allowLoginTun = false;
        interrupted.clear();
        email.clear();
        choice.clear();
        groupName.clear();
        information.clear();
        filter.clear();
        logs.clear();
        const int previous = std::exchange(activeSubscription, -1);
        for (int i = 0; i < subscriptions.size(); ++i) {
            const int which = (std::max(0, previous) + i) % int(subscriptions.size());
            auto& entry = subscriptions[which];
            try {
                data = entry.open();
            } catch (...) {
                continue;
            }
            activeSubscription = which;
            entry.archive.clear();
            subscription = entry.url;
            updated = entry.updated;
            choice = entry.choice;
            groupName = entry.group;
            explicitChoice = entry.pinned;
            selectionExpired = entry.selectionExpired;
            autoOn = entry.automatic;
            simple = entry.simple;
            break;
        }
        indexNodes();
        const bool ok =
            (network && testProfilePath.isEmpty()) ||
            (subscriptions.isEmpty() ? !QFile::exists(profilePath()) || QFile::remove(profilePath()) : save());
        if (!ok) {
            restoreProfile(before);
            render(Profile);
            QMessageBox::warning(this, "MaoLink", "未能清除本机数据，已取消退出。请检查目录权限后重试。");
            return;
        }
        render(Profile);
    });
}
ServiceCall Window::serviceCall() {
    return [this](string op, Json params, std::function<void(Json)> success, Failure failure) {
        if (!accountActive()) {
            failure("请先选择账号订阅");
            return;
        }
        auto host = base.toStdWString();
        auto token = data.token;
        const bool change = QStringList{"deviceKick", "storeRedirect", "save",     "checkout",
                                        "cancel",     "newInvite",     "transfer", "withdraw"}
                                .contains(q(op));
        task(
            [this, op, params = std::move(params), host, token, success] {
                auto result = ml::maomaoyun().service(host, token, op, params, network);
                return [success, result = std::move(result)]() mutable { success(std::move(result)); };
            },
            std::move(failure), change);
    };
}
void Window::toggleRouting() {
    if (busy || connected() || !ready() || data.routing.empty())
        return;
    cancelMeasure();
    engine.stop();
    running = false;
    // Only the runtime overlay changes. Keep the complete subscription and its
    // validated routing together for retries, reloads and subsequent updates.
    simple = !simple;
    autoOn = explicitChoice = false;
    choice.clear();
    groupName.clear();
    information.clear();
    indexNodes();
    save();
    log(simple ? "已切换为单组，订阅分组与规则已暂停" : "正在重新加载订阅分组与规则");
    launch(false);
}
// WFP filters survive an unexpected process exit and even a stopped service.
// An unavailable control pipe never proves that a previous block was removed.
void Window::recordGuard(std::optional<bool> verified, bool requested) {
    if (verified == false && guardPending)
        cancelStartupRecovery();
    guardConfirmed = verified.value_or(false);
    guardPending = verified.value_or(guardPending || requested);
    if (!guardPending)
        guardWarningQueued = false;
    if (network)
        return;
    try {
        QSettings prefs(local::dataDir() + "/appearance.ini", QSettings::IniFormat);
        if (guardPending)
            prefs.setValue("networkGuardPending", true);
        else
            prefs.remove("networkGuardPending");
    } catch (...) {
        log("无法保存网络保护状态", Level::Warning);
    }
}
void Window::warnPendingGuard() {
    guardWarningQueued = false;
    if (!guardPending || connected() || !quietLogin || isVisible() || ending)
        return;
    // Windows can run our login entry before Explorer creates its tray.
    if (!tray) {
        guardWarningQueued = true;
        return;
    }
    tray->showMessage("MaoLink", ui::caption("网络保护可能仍在生效，请重新连接或在设置中解除保护"),
                      QSystemTrayIcon::Warning, 8000);
}
void Window::reconcileGuard() {
    if (network || running || busy)
        return;
    try {
        QSettings prefs(local::dataDir() + "/appearance.ini", QSettings::IniFormat);
        guardPending = guardPending || prefs.value("networkGuardPending", false).toBool();
    } catch (...) {
    }
    recordGuard(ml::serviceMode::guardState());
}

bool Window::prepareConnection(Done after, bool confirmedTun, bool restoring) {
    using State = ml::serviceMode::State;
    const bool service = !network && ml::serviceMode::enabled();
    const bool strict = !runtime.allowDirectFallback;
    if (!service && !strict)
        return true;
    const auto state = network ? State::Missing : ml::serviceMode::state();
    if (service && state == State::Ready)
        return true;
    if (restoring) {
        information = "自动连接已暂停，请点击连接，选择用户模式或恢复服务保护";
        log(information, Level::Warning);
        render(page);
        notify(information);
        return false;
    }
    const auto answer = connectionChoice(this, state, strict, guardPending, route == "tun");
    if (answer == ConnectionChoice::Manage) {
        navigate(Advanced);
        return false;
    }
    if (answer == ConnectionChoice::Cancel || busy || connected() || ending || quitting)
        return false;
    const bool useService = answer == ConnectionChoice::Service;
    if ((!useService && guardPending) || (useService && network)) {
        notify(useService ? "离线检查不操作系统服务" : "请先解除现有网络保护，再使用用户模式");
        return false;
    }
    auto connectWithChoice = [this, useService, after, confirmedTun] {
        if (quitting || ending)
            return;
        if (!useService && !runtime.allowDirectFallback) {
            auto next = runtime;
            next.allowDirectFallback = true;
            if (!storeRuntime(next)) {
                render(page);
                return;
            }
            refreshRoutingChoices();
            log("已选择免安装的用户模式，允许直连回退");
        }
        information.clear();
        render(page);
        launch(true, after, confirmedTun);
    };
    // An unprivileged first connection needs neither the broker nor UAC.
    if (!service && !useService) {
        // A strict warm-up has a filtered global configuration. A user-mode
        // connection must load the original selectors and routing preference.
        if (running)
            disconnectCore(connectWithChoice, StopReason::Restart);
        else
            connectWithChoice();
        return false;
    }
    auto proceed = [this, state, useService, connectWithChoice] {
        if (quitting || ending)
            return;
        const auto owner = static_cast<std::uintptr_t>(winId());
        task([this, state, useService, connectWithChoice, owner] {
            const auto error = ml::serviceMode::selectForConnection(useService, state, owner);
            return [this, error, connectWithChoice] {
                if (error.isEmpty()) {
                    connectWithChoice();
                    return;
                }
                information = error + "。可再次点击连接选择运行模式。";
                log(information, Level::Warning);
                render(page);
                notify(information);
            };
        });
    };
    if (running)
        disconnectCore(proceed, StopReason::Restart);
    else
        proceed();
    return false;
}

void Window::launch(bool connectNow, Done after, bool confirmedTun, Json recovery) {
    if (busy || !ready() || connected())
        return;
    if (selectionExpired) {
        if (connectNow || after) {
            navigate(Nodes);
            notify(ui::caption("原节点已不在该组，请重新选择"));
        }
        return;
    }
    if (ml::serviceMode::operationPending()) {
        notify("服务操作尚未完成，请稍后启动内核");
        return;
    }
    if (network && connectNow && route != "local") {
        notify("离线测试只允许本地端口");
        return;
    }
    const bool protectNetwork = connectNow && !runtime.allowDirectFallback;
    if (guardPending && !protectNetwork) {
        if (connectNow || after)
            notify("网络保护仍可能生效，请在设置管理中核对服务并解除保护");
        return;
    }
    if (connectNow && !prepareConnection(after, confirmedTun, !recovery.empty()))
        return;
    if (connectNow && route == "tun" && !confirmedTun &&
        !confirm(this, "TUN 模式",
                 ml::serviceMode::enabled() ? "Windows 服务将创建虚拟网卡并调整系统路由。继续吗？"
                                            : "启用 TUN 会创建虚拟网卡并调整系统路由，需要管理员权限。继续吗？"))
        return;
    cancelMeasure();
    const bool tun = connectNow && route == "tun", system = connectNow && route == "system";
    const auto preferred = !recovery.empty() && explicitChoice ? recovery.at("choice").get<string>()
                           : (autoOn || explicitChoice)        ? choice.toStdString()
                                                               : string{};
    const auto key = groupName.toStdString();
    if (protectNetwork && explicitChoice && ml::directTarget(preferred)) {
        notify("严格保护禁止直连，请先选择一个代理节点");
        navigate(Nodes);
        return;
    }
    // The broker installs the guard after local configuration and port validation.
    // On a failed handshake, query only after releasing the exclusive session pipe.
    auto failedGuard = std::make_shared<std::optional<bool>>();
    const bool freshGuard = protectNetwork && !guardPending;
    if (protectNetwork)
        ml::serviceMode::resetGuardRequest();
    task(
        [this, tun, system, preferred, key, connectNow, after, recovery, protectNetwork, failedGuard,
         freshGuard, build = chosenCore(), opts = runtime] {
            bool proxyApplied = false;
            try {
                const bool restoring = !recovery.empty();
                const auto proxyStart = !restoring ? local::ProxyStart::Manual
                                      : loginLaunch ? local::ProxyStart::Login : local::ProxyStart::Recovery;
                if (system)
                    local::preflightProxy(proxyStart);
                const bool newSession = !engine.running() || tun || protectNetwork;
                bool rolledBack = false;
                auto start = [&] {
                    engine.start(data.files.yaml, port, mode.toStdString(), tun,
                                 simple ? Json::object() : data.routing, key, true,
                                 excludedNames(terms), unifiedDelay, data.nodeDns,
                                 policy, data.mainGroup, false, opts, protectNetwork,
                                 explicitChoice ? preferred : string{},
                                 restoring ? recovery.at("type").get<string>() : string{},
                                 !connectNow && !opts.allowDirectFallback, autoOn);
                };
                if (newSession) {
                    engine.setCore(build);
                    try {
                        start();
                    } catch (...) {
                        if (build.bundled())
                            throw;
                        // Retry the identical configuration once. Neither rules nor selectors are stripped.
                        auto first = std::current_exception();
                        engine.setCore({});
                        try {
                            start();
                            rolledBack = true;
                        } catch (...) {
                            std::rethrow_exception(first);
                        }
                    }
                }
                if (engine.group() != key && !key.empty()) {
                    for (const auto& g : engine.groups())
                        if (g.name == key) {
                            engine.setGroup(key);
                            break;
                        }
                }
                const auto available = engine.nodes();
                const auto active = engine.group();
                const auto selectors = engine.groups();
                const bool kernelSelection = std::any_of(selectors.begin(), selectors.end(), [](const auto& g) {
                    return g.type == "URLTest";
                });
                if (restoring) {
                    const auto it = std::find_if(selectors.begin(), selectors.end(),
                                                 [&](const auto& g) { return g.name == key; });
                    if (active != key || it == selectors.end() || recovery.at("type") != it->type)
                        throw std::runtime_error("原代理组已变更，未自动重连，请重新选择");
                    if (!recovery.at("dynamic").get<bool>() &&
                        (preferred.empty() ||
                         std::find(available.begin(), available.end(), preferred) == available.end()))
                        throw std::runtime_error("原节点已不在该组，未自动重连，请重新选择");
                }
                if (autoOn && !kernelSelection) {
                    QStringList eligible;
                    for (const auto& n : available)
                        if (types.contains(q(n)) && !local::excluded(terms, q(n)))
                            eligible << q(n);
                    if (eligible.empty())
                        throw std::runtime_error("没有符合优选条件的节点，请调整关键词或关闭优选");
                    engine.select(eligible.contains(q(preferred)) ? preferred : eligible[0].toStdString());
                } else if (explicitChoice && !preferred.empty()) {
                    if (std::find(available.begin(), available.end(), preferred) == available.end())
                        throw std::runtime_error("原节点已不在该组，请重新选择");
                    engine.select(preferred);
                }
                auto actual = engine.groups();
                auto group = engine.group();
                auto selectedName = engine.selected();
                if (restoring && !recovery.at("dynamic").get<bool>() && selectedName != preferred)
                    throw std::runtime_error("未能选中原节点，已取消自动重连");
                if (tun)
                    engine.enableTun();
                if (system) {
                    // The broker independently checks that this lease created the block.
                    local::takeOverProxy(proxyStart, freshGuard,
                                         [this, proxyStart] { return local::prepareProxy(port, proxyStart); },
                                         local::enableProxy, [this] { engine.cancelProxyStart(); });
                    proxyApplied = true;
                }
                if (!engine.running())
                    throw std::runtime_error("内核意外退出");
                return [this, actual = std::move(actual), group, selectedName, connectNow, after, newSession,
                        rolledBack, build, restoring, protectNetwork]() mutable {
                    if (newSession) {
                        activeCore = rolledBack ? QString::fromLatin1(ml::bundledCoreVersion) : build.version();
                        if (rolledBack && installed.version() == build.version())
                            rollbackCore(true);
                        traffic.resetSession();
                        traffic.sample(ml::Stats{});
                    }
                    running = true;
                    information.clear();
                    routingError.clear();
                    groups = std::move(actual);
                    groupName = q(group);
                    if (hasAutoGroup())
                        autoOn = false;
                    if (const auto* test = urlTest(groupName)) {
                        autoOn = false;
                        explicitChoice = !test->fixed.empty();
                    }
                    choice = q(selectedName);
                    if (connectNow) {
                        guardWarningQueued = false;
                        if (protectNetwork) {
                            recordGuard(true);
                            log("严格防泄漏已启用 · 非代理网络连接将被 Windows 拦截");
                        }
                        connectedAt = QDateTime::currentMSecsSinceEpoch();
                        history.clear();
                    }
                    log(connectNow ? "已连接 · " + route : coreName() + " 已就绪，可选择节点和测速");
                    save();
                    render(page);
                    if (restoring && loginLaunch)
                        log("已按上次使用的节点或自动选线策略完成开机连接");
                    else if (restoring) {
                        log("上次连接异常中断，已按原设置重连");
                        notify("已恢复上次异常中断的连接");
                    }
                    if (after)
                        after();
                    else if (autoOn)
                        measure(true);
                };
            } catch (...) {
                if (proxyApplied && !protectNetwork) {
                    try {
                        local::restoreProxy();
                    } catch (...) {
                    }
                }
                engine.stop();
                if (protectNetwork && ml::serviceMode::guardRequested())
                    *failedGuard = ml::serviceMode::guardState();
                throw;
            }
        },
        [this, failedGuard, protectNetwork](QString e) {
            running = false;
            if (protectNetwork && ml::serviceMode::guardRequested())
                recordGuard(*failedGuard, true);
            if (guardPending) {
                e += "。 " + ui::caption("网络保护可能仍在生效，请重新连接或在设置中解除保护");
                warnPendingGuard();
            }
            connectedAt = 0;
            const bool incompatible = !simple && !data.routing.empty() && e.startsWith("订阅分流");
            routingError = incompatible ? e : QString{};
            information = incompatible ? QString{} : e;
            log("内核启动失败 · " + e, Level::Error);
            render(page);
            // A routing warning in subscription details may be collapsed or below the fold.
            if (!incompatible || (page != Home && page != Nodes))
                notify(e);
        });
}
void Window::disconnectCore(Done after, StopReason reason) {
    if (busy)
        return;
    clearSession();
    cancelMeasure();
    const bool release = reason == StopReason::Disconnect && guardPending && !network;
    task([this, after, release, reason] {
        bool restored = true;
        if (!network && (reason != StopReason::Failure || !guardPending)) {
            try {
                local::restoreProxy();
            } catch (...) {
                restored = false;
            }
        }
        std::optional<ml::Stats> finalSample;
        try {
            if (engine.running())
                finalSample = engine.stats();
        } catch (...) {
        }
        engine.stop();
        bool guardReleased = false;
        if (release) {
            try {
                ml::serviceMode::releaseGuard();
                guardReleased = true;
            } catch (...) {
                guardReleased = ml::serviceMode::guardState() == false;
            }
        }
        return [this, after, restored, finalSample, release, guardReleased] {
            stopping = false;
            if (finalSample)
                traffic.sample(*finalSample);
            running = false;
            connectedAt = 0;
            history.clear();
            stats = {};
            traffic.resetSession();
            traffic.save();
            log("内核已停止");
            if (guardReleased) {
                recordGuard(false);
                log("已主动解除网络保护");
            } else if (release) {
                recordGuard(std::nullopt, true);
                log("网络保护解除失败，请启动服务后在设置管理中重试", Level::Error);
                notify("网络可能仍被保护规则阻断，请启动服务后重试解除");
            }
            if (!restored) {
                log("恢复系统代理失败，已保留恢复记录", Level::Error);
                if (confirm(this, "系统代理", "已停止内核，但未能恢复系统代理。是否立即重试恢复？")) {
                    try {
                        local::restoreProxy();
                    } catch (...) {
                        QMessageBox::warning(this, "系统代理",
                                             "请检查 Windows 代理设置。本程序将在退出或下次启动时重试。");
                    }
                }
            }
            if (after)
                after();
            else
                render(page);
        };
    });
}
void Window::selectNode(QString node, bool automatic) {
    if (busy || !ready() || (automatic && node == selected()) || !displayed().contains(node))
        return;
    if (automatic && (!autoOn || !running || explicitChoice || hasAutoGroup() ||
                      !types.contains(node) || local::excluded(terms, node)))
        return;
    if (!runtime.allowDirectFallback && ml::directTarget(node.toStdString())) {
        notify("严格保护禁止直连，请选择代理节点或代理组");
        return;
    }
    if (!automatic)
        cancelMeasure();
    if (!running) {
        choice = node;
        if (selectionExpired)
            information.clear();
        selectionExpired = false;
        for (auto& g : groups)
            if (q(g.name) == groupName) {
                g.now = node.toStdString();
                if (g.type == "URLTest")
                    g.fixed = g.now;
            }
        autoOn = false;
        explicitChoice = true;
        save();
        render(Nodes);
        return;
    }
    auto group = groupName;
    const bool resume = !automatic && urlTest(node) != nullptr;
    task(
        [this, group, node, automatic, resume] {
            if (engine.group() != group.toStdString())
                engine.setGroup(group.toStdString());
            if (resume)
                engine.clearSelection(node.toStdString());
            engine.select(node.toStdString());
            auto state = engine.groups();
            return [this, state = std::move(state), node, automatic] {
                if (!automatic) {
                    autoOn = false;
                    autoInfo.clear();
                }
                groups = state;
                liveNode.clear();
                choice = node;
                explicitChoice = !automatic;
                save();
                log(automatic ? "智能优选已切换节点" : "手动选择已生效");
                if (automatic && page == Nodes)
                    drawGrid();
                else if (page == Nodes || page == Home || page == Profile)
                    render(page);
            };
        },
        [this](QString e) {
            if (autoOn)
                repeat.start(300000);
            notify(e);
            if (page == Nodes)
                render(Nodes);
        });
}
void Window::resumeUrlTest() {
    if (busy || !urlTest(groupName))
        return;
    cancelMeasure();
    if (!running) {
        if (selectionExpired)
            information.clear();
        selectionExpired = false;
        for (auto& g : groups)
            if (q(g.name) == groupName) {
                g.fixed.clear();
                g.now = g.nodes.empty() ? string{} : g.nodes.front();
            }
        autoOn = explicitChoice = false;
        autoInfo.clear();
        choice.clear();
        save();
        render(Nodes);
        return;
    }
    task([this] {
        engine.clearSelection();
        auto now = engine.selected();
        auto state = engine.groups();
        return [this, now, state = std::move(state)] {
            groups = state;
            autoOn = explicitChoice = false;
            autoInfo.clear();
            choice = q(now);
            save();
            render(Nodes);
        };
    });
}
void Window::setAuto(bool enabled, QString text, bool run) {
    if (busy)
        return;
    if (enabled && hasAutoGroup()) {
        notify("此组由订阅自动选择，无需再开启智能优选");
        return;
    }
    QStringList next;
    bool reload = false;
    try {
        next = local::keywords(text);
        if (next != terms && running && !simple && data.routing.contains("proxy-groups"))
            reload = engine.automaticGroupsChanged(excludedNames(next));
    } catch (const std::exception& e) {
        notify(QString::fromUtf8(e.what()) + "，未保存更改");
        return;
    }
    if (enabled && candidates(next).isEmpty()) {
        notify(candidates({}).isEmpty() ? "当前组没有可直接优选的节点，请选择包含节点的组"
                                        : "所有节点均被排除，请调整关键词");
        return;
    }
    if (reload && connected() &&
        !confirm(this, "更新自动选择范围",
                 "新排除词会改变订阅自动组，需断开连接并重新加载内核。应用后请手动重新连接。继续吗？"))
        return;
    const bool retry = !running && next != terms && information.startsWith("自动代理组");
    cancelMeasure();
    auto apply = [this, next, enabled, run, reload, retry] {
        const bool changed = terms != next;
        terms = next;
        if (changed && !running)
            indexNodes();
        if (enabled || autoOn)
            explicitChoice = false;
        autoOn = enabled;
        if (enabled && selectionExpired) {
            selectionExpired = false;
            information.clear();
        }
        autoInfo.clear();
        save();
        if (selectionExpired) {
            render(Nodes);
            return;
        }
        if (reload || retry || (enabled && !running)) {
            launch(false);
            return;
        }
        render(Nodes);
        if (enabled && run)
            measure(true);
        else
            notify("设置已保存");
    };
    if (reload)
        disconnectCore(apply);
    else
        apply();
}
void Window::cancelMeasure() {
    reconfirm = false;
    liveNode.clear();
    measuredNode.clear();
    measuredAt.invalidate();
    ++generation;
    remaining = 0;
    optimizing = false;
    repeat.stop();
}
void Window::pollLink(bool force) {
    if (!force && linkPoll.isValid() && linkPoll.elapsed() < 5000)
        return;
    linkPoll.start();
    const auto next = network ? QStringLiteral("test") : physicalLink();
    if (healthLink.isEmpty()) {
        healthLink = next;
        return;
    }
    if (healthLink == next)
        return;
    healthLink = next;
    cancelMeasure();
    delays.clear();
    healthUpdated.invalidate();
    linkSettling.start();
    autoInfo = next == "offline" ? "未检测到默认网关，暂停记录健康度"
               : autoOn && running ? "网络已切换，稳定后将自动复测"
                                   : "网络已切换，已更新当前网络的健康度";
    if (autoOn && running && next != "offline")
        repeat.start(8100);
    if (page == Nodes && gridArea) {
        refreshHealth();
        drawGrid();
        if (autoLabel)
            autoLabel->setText(autoInfo);
        if (pingButton) {
            pingButton->setEnabled(!candidates({}).isEmpty());
            pingButton->setText("全部测速");
        }
    }
}
void Window::persistHealth() {
    if (healthBlocked || healthPath.isEmpty())
        return;
    // Keep disk I/O and DPAPI off the UI thread. Serialize writes so a slower
    // earlier save can never overwrite a later round or a user-initiated clear.
    task([path = healthPath, copy = healthCache]() -> Done {
        local::write(path, copy);
        return {};
    }, [this](QString) {
        log("节点健康度无法保存，暂时仅保留在内存中", Level::Warning);
        notify("无法保存节点健康度，请检查本机存储");
    }, false, &healthWrites);
}
void Window::refreshHealth(const QStringList& measured) {
    if (!healthLoaded) {
        healthWrites.setMaxThreadCount(1);
        healthLoaded = true;
        if (!network) {
            try {
                healthPath = local::dataDir() + "/node-health.dpapi";
                healthCache = local::read(healthPath);
            } catch (...) {
                healthBlocked = true;
                log("本机测速历史未能读取，清空历史后可恢复保存", Level::Warning);
            }
        }
    }
    const bool smart = !measured.isEmpty() && optimizing && autoOn && !explicitChoice && !hasAutoGroup();
    const bool transient = (linkSettling.isValid() && linkSettling.elapsed() < 8000) || healthLink == "offline";
    Json round = Json::object();
    if (!transient)
        for (const auto& name : measured)
            round[name.toStdString()] = delays.value(name);
    auto source = accountSource ? base + "/" + email : subscription;
    if (!accountSource && activeSubscription >= 0 && activeSubscription < subscriptions.size()) {
        const auto& current = subscriptions.at(activeSubscription);
        // Pasted subscriptions and merged snapshots can be renamed and their
        // old display names reused. A library ID survives renaming and sorting.
        source = !current.url.isEmpty() ? current.url : !current.file.isEmpty() ? current.file : current.libraryId;
    }
    Json request = {{"now", QDateTime::currentSecsSinceEpoch()}, {"smart", smart && !transient},
                    {"scope", Json::array({source.toStdString(), healthLink.toStdString(), unifiedDelay})},
                    {"current", selected().toStdString()}, {"confirmed", reconfirm}, {"level", smartLevel},
                    {"round", std::move(round)}, {"endpoints", endpoints}};
    Json report;
    try {
        report = ml::health::update(healthCache, request);
    } catch (...) {
        healthBlocked = true;
        log("本机测速历史无效，清空历史后可恢复保存", Level::Warning);
        report = ml::health::update(Json::object(), request);
    }
    const bool changed = healthCache != report.at("history") &&
                         (!healthCache.empty() || !report.at("history").at("records").empty());
    healthCache = std::move(report.at("history"));
    healthNodes = std::move(report.at("nodes"));
    healthUpdated.start();
    if (changed)
        persistHealth();
    if (measured.isEmpty())
        return;
    autoInfo = transient ? "网络尚未稳定，本轮未计入健康度" : q(report.at("reason").get<string>());
    if (healthBlocked)
        autoInfo += " · 历史无法保存";
    if (smart) {
        const auto result = q(report.at("pick").get<string>());
        const bool deferred = busy && !result.isEmpty();
        reconfirm = report.value("retry", false);
        if (!result.isEmpty() && !deferred)
            selectNode(result, true);
        if (healthLink != "offline")
            repeat.start(deferred ? 3000 : reconfirm || transient ? 12000 : 300000);
    } else if (autoOn && !repeat.isActive()) {
        repeat.start(300000);
    }
}
void Window::compareDelay(const QString& node) {
    if (busy || ending || !types.contains(node))
        return;
    if (remaining) {
        notify("请等待本轮测速完成");
        return;
    }
    if (!running) {
        launch(false, [this, node] { compareDelay(node); });
        return;
    }
    const auto id = ++generation;
    remaining = 1;
    if (pingButton)
        pingButton->setEnabled(false);
    if (autoLabel)
        autoLabel->setText("正在对比 HTTP 和 HTTPS 延迟…");
    // Values are only for comparison. Do not select the node or mix a plain
    // HTTP measurement into the HTTPS results used by automatic selection.
    auto finish = [this, id, node](int http, int https) {
        if (ending || generation != id)
            return;
        remaining = 0;
        auto duration = [](int ms) { return ms > 0 ? QString::number(ms) + " ms" : QString("失败或超时"); };
        autoInfo = QString("%1  ·  HTTP %2  /  HTTPS %3").arg(node, duration(http), duration(https));
        if (autoLabel)
            autoLabel->setText(autoInfo);
        if (pingButton) {
            pingButton->setText("全部测速");
            pingButton->setEnabled(true);
        }
        if (autoOn && !repeat.isActive())
            repeat.start(300000);
    };
    task(
        [this, node, finish] {
            auto name = node.toStdString();
            int http = engine.delay(name, true);
            int https = engine.delay(name);
            return [finish, http, https] { finish(http, https); };
        },
        [finish](QString) { finish(-1, -1); }, false, &probes);
}
void Window::measure(bool automatic) {
    if (ending || !ready() || (automatic && (!autoOn || explicitChoice || hasAutoGroup())))
        return;
    if (busy || remaining) {
        if (automatic && autoOn)
            repeat.start(3000);
        return;
    }
    if (!running) {
        launch(false, [this, automatic] { measure(automatic); });
        return;
    }
    pollLink(true);
    if (automatic) {
        if (healthLink == "offline")
            return;
        const auto wait = linkSettling.isValid() ? 8000 - linkSettling.elapsed() : 0;
        if (wait > 0) {
            repeat.start(int(std::min<qint64>(wait, 8000)) + 300);
            return;
        }
    }
    auto list = candidates(automatic ? terms : QStringList{});
    if (list.isEmpty()) {
        notify("没有可测速的候选节点");
        return;
    }
    const int id = ++generation;
    remaining = int(list.size());
    optimizing = automatic;
    if (automatic)
        repeat.stop();
    else
        reconfirm = false;
    log(QString("测速开始，共 %1 个节点").arg(list.size()), Level::Debug);
    for (const auto& name : list) {
        delays.remove(name);
        updateDelayLabel(name);
    }
    auto queue = std::make_shared<QStringList>(list);
    if (autoLabel)
        autoLabel->setText(automatic ? "正在测试候选节点…" : "正在测速…");
    if (pingButton)
        pingButton->setEnabled(false);
    for (int i = 0; i < probeLimit && !queue->isEmpty(); ++i)
        nextProbe(queue, id);
}
void Window::nextProbe(std::shared_ptr<QStringList> queue, int id) {
    auto name = queue->takeFirst();
    auto watcher = new QFutureWatcher<int>(this);
    connect(watcher, &QFutureWatcher<int>::finished, this, [this, watcher, name, queue, id] {
        int ms = watcher->result();
        watcher->deleteLater();
        if (ending || generation != id)
            return;
        delays[name] = ms;
        // The overview uses the same HTTPS check. Reuse the current round
        // instead of scheduling another connection to this node.
        if (connected() && name == liveNode) {
            measuredAt.start();
            measuredNode = name;
            measuredMs = ms;
        }
        --remaining;
        if (!queue->isEmpty())
            nextProbe(queue, id);
        if (pingButton)
            pingButton->setText(remaining ? QString("剩余 %1").arg(remaining) : "全部测速");
        updateDelayLabel(name);
        if (gridArea && sort == 1 && remaining && !sortRefresh.isActive())
            sortRefresh.start();
        if (remaining)
            return;
        if (pingButton)
            pingButton->setEnabled(true);
        pollLink(true);
        if (id != generation)
            return;
        refreshHealth(candidates(optimizing ? terms : QStringList{}));
        if (gridArea)
            drawGrid();
        optimizing = false;
        if (autoLabel)
            autoLabel->setText(autoInfo);
    });
    watcher->setFuture(QtConcurrent::run(&probes, [this, name] {
        try {
            return engine.delay(name.toStdString());
        } catch (...) {
            return -1;
        }
    }));
}
void Window::probeOverview() {
    if (!connected() || page != Home || effectiveMode() == "direct" || !isVisible() || isMinimized() ||
        lightweight || overviewProbing || remaining || !types.contains(liveNode))
        return;
    if (measuredNode == liveNode && measuredAt.isValid() && measuredAt.elapsed() < 30000)
        return;
    overviewProbing = true;
    const auto finish = [this, name = liveNode, id = generation](int ms) {
        overviewProbing = false;
        if (!connected() || id != generation || name != liveNode)
            return;
        measuredAt.start();
        measuredNode = name;
        measuredMs = ms;
        metrics();
    };
    task([this, name = liveNode.toStdString(), finish] {
        auto ms = engine.delay(name);
        return [finish, ms] { finish(ms); };
    }, [finish](QString) { finish(-1); }, false, &probes);
}

void Window::tick() {
    metrics();
    refreshDueSubscription();
    refreshUsage(false);
    if (!ending && ready() && ((autoOn && running) || remaining || (page == Nodes && isVisible()))) {
        pollLink();
        if (page == Nodes && gridArea && !remaining && healthUpdated.isValid() && healthUpdated.elapsed() > 900000) {
            refreshHealth();
            drawGrid();
        }
    }
    if (!running || busy || sampling || ending)
        return;
    if (!engine.running()) {
        log(guardPending ? "内核意外退出，网络保护保持启用" : "内核意外退出，正在恢复代理", Level::Error);
        disconnectCore({}, StopReason::Failure);
        return;
    }
    sampling = true;
    auto id = generation;
    task(
        [this, id, share = page == Connections && isVisible() && !lightweight,
         dynamic = urlTest(groupName) != nullptr, currentChoice = selected().toStdString(),
         overview = connected() && page == Home && isVisible() && !isMinimized() && !lightweight] {
            auto snap = engine.stats(share);
            // A manual selector only changes through selectNode/setGroup. URLTest can
            // move on its own, independent of the UI.
            auto current = dynamic ? engine.selected() : string{};
            string resolved;
            if (overview) {
                try {
                    resolved = engine.resolveNode(current.empty() ? currentChoice : current);
                } catch (...) {
                    // A missing selector must not discard traffic statistics.
                }
            }
            return [this, snap = std::move(snap), current = std::move(current), resolved, overview, id]() mutable {
                sampling = false;
                if (!running || busy || id != generation)
                    return;
                traffic.sample(snap);
                stats = std::move(snap);
                history.append(ui::Chart::Sample{stats.down, stats.up});
                if (history.size() > ui::Chart::capacity)
                    history.removeFirst();
                if (!current.empty() && choice != q(current)) {
                    choice = q(current);
                    if (page == Nodes)
                        drawGrid();
                }
                if (overview && connected() && page == Home) {
                    if (liveNode != q(resolved)) {
                        liveNode = q(resolved);
                        measuredAt.invalidate();
                        measuredNode.clear();
                        render(Home);
                    }
                    probeOverview();
                }
                metrics();
                refreshTray();
            };
        },
        [this](QString) { sampling = false; }, false);
}
