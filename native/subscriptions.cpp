#include "window.hpp"
#include "preferences.hpp"
#include "plan_usage.hpp"
#include "subscription_merge.hpp"
#include "subscription_store.hpp"
#include <QDesktopServices>
#include <QtEndian>
#include <tuple>

using namespace ui;
namespace {
using Json = mx::Json;
using Entry = ml::Subscription;
constexpr qint64 hour = 3600000;
constexpr quint32 maxArchive = 64 * 1024 * 1024;

QString titleFor(const QString& url, const QString& file) {
    if (!url.isEmpty())
        return QUrl(url).host().left(64);
    return file.isEmpty() ? QString("本地订阅") : QFileInfo(file).completeBaseName().left(64);
}
bool looksLikeAddress(const QString& value) {
    static const QRegularExpression marker(R"(://|(?:^|[?&])(token|password|secret|auth)=)",
                                           QRegularExpression::CaseInsensitiveOption);
    return marker.match(value).hasMatch();
}
QString uniqueTitle(const QList<Entry>& list, QString name, int except = -1) {
    name = name.simplified().left(64);
    if (name.isEmpty())
        name = "本地订阅";
    auto candidate = name;
    for (int suffix = 2;; ++suffix) {
        bool taken = false;
        for (int i = 0; i < list.size(); ++i)
            if (i != except && list.at(i).name.compare(candidate, Qt::CaseInsensitive) == 0)
                taken = true;
        if (!taken)
            return candidate;
        candidate = name.left(56) + QString(" (%1)").arg(suffix);
    }
}
std::set<std::string> filteredNames(const account::Result& result, const QStringList& terms, bool simple) {
    std::set<std::string> excluded;
    if (simple || terms.isEmpty() || !result.routing.contains("proxy-groups"))
        return excluded;
    const auto cfg = Json::parse(result.files.yaml);
    for (const auto& node : cfg.at("proxies")) {
        const auto& name = node.at("name").get_ref<const std::string&>();
        if (local::excluded(terms, QString::fromStdString(name)))
            excluded.insert(name);
    }
    return excluded;
}
} // namespace

void ml::Subscription::capture(const account::Result& data, bool accountSettings) {
    // Store the normalized node list and original routing together. Session
    // identifiers and quota are owned by the login, never by an archive.
    if (!data.files.count)
        throw std::runtime_error("订阅没有可保存的节点");
    Json body = {{"yaml", data.files.yaml},        {"routing", data.routing}, {"original", data.original},
                 {"source", data.source},          {"preview", data.preview}, {"skipped", data.skipped},
                 {"issue", mx::narrow(data.issue)}};
    if (accountSettings) {
        body["nodeDns"] = data.nodeDns;
        body["mainGroup"] = data.mainGroup;
        body["profileGen"] = data.profileGen;
    }
    const auto raw = body.dump();
    if (raw.size() > maxArchive)
        throw std::runtime_error("订阅过大，无法保存");
    archive = qCompress(reinterpret_cast<const uchar*>(raw.data()), int(raw.size()), 1).toBase64();
    if (archive.isEmpty())
        throw std::runtime_error("订阅保存失败");
    count = data.files.count;
}

account::Result ml::Subscription::open(bool accountSettings) const {
    const auto packed = QByteArray::fromBase64(archive);
    if (packed.size() <= 4 || qFromBigEndian<quint32>(packed.constData()) > maxArchive)
        throw std::runtime_error("订阅快照不可用，请更新订阅");
    const auto raw = qUncompress(packed);
    const auto body = Json::parse(raw.constBegin(), raw.constEnd());
    account::Result result;
    result.files = mx::makeFiles(Json::parse(body.at("yaml").get_ref<const std::string&>()).at("proxies"));
    if (!result.files.count || result.files.count != count)
        throw std::runtime_error("订阅节点不可用，请更新订阅");
    result.routing = body.at("routing");
    result.original = body.at("original");
    result.source = body.at("source").get<std::string>();
    result.preview = body.at("preview").get<int>();
    result.skipped = body.at("skipped").get<int>();
    result.issue = mx::widen(body.at("issue").get<std::string>());
    if (accountSettings) {
        if (result.source == "profile")
            result.nodeDns = body.value("nodeDns", Json::object());
        result.mainGroup = body.value("mainGroup", "");
        result.profileGen = body.value("profileGen", std::int64_t{});
    }
    account::recoverRouting(result);
    return result;
}

bool ml::Subscription::due(qint64 now) const {
    return !url.isEmpty() && hours > 0 && now - std::max(updated, attempted) >= hours * hour;
}

QString ml::Subscription::usageSummary() const {
    return url.isEmpty() ? QString() : ml::plan::Usage(usage).summary();
}
bool ml::Subscription::usageWarning() const {
    return !url.isEmpty() && !ml::plan::Usage(usage).warnings.isEmpty();
}

Json ml::Subscription::state(bool active) const {
    Json item = {{"name", name.toStdString()}, {"url", url.toStdString()},
                 {"file", file.toStdString()}, {"updated", updated},
                 {"attempted", attempted},     {"hours", hours},
                 {"failed", failed},           {"count", count}};
    if (!name.isEmpty()) {
        item["libraryId"] = libraryId.toStdString();
        item["snapshot"] = snapshot;
        if (snapshot && !mergedFrom.isEmpty())
            item["mergedFrom"] = mergedFrom.join(',').toStdString();
    }
    if (!url.isEmpty() && !usage.empty())
        item["usage"] = usage;
    if (!active) {
        item["archive"] = archive.toStdString();
        item["group"] = group.toStdString();
        item["choice"] = choice.toStdString();
        item["pinned"] = pinned;
        item["selectionExpired"] = selectionExpired;
        item["simple"] = simple;
        item["auto"] = automatic;
    }
    return item;
}

ml::Subscription ml::Subscription::read(const Json& item) {
    Subscription source;
    auto text = [&](const char* key) { return QString::fromStdString(item.value(key, "")); };
    source.name = text("name");
    if (QRegularExpression("^[a-f0-9]{32}$").match(text("libraryId")).hasMatch())
        source.libraryId = text("libraryId");
    source.snapshot = item.value("snapshot", false);
    if (source.snapshot && !text("mergedFrom").isEmpty())
        source.mergedFrom = text("mergedFrom").split(',');
    source.url = text("url");
    if (!source.url.isEmpty() && item.contains("usage") && item.at("usage").is_object())
        source.usage = item.at("usage");
    source.file = text("file");
    source.group = text("group");
    source.choice = text("choice");
    source.pinned = item.value("pinned", false);
    source.selectionExpired = item.value("selectionExpired", false);
    source.simple = item.value("simple", false);
    source.automatic = item.value("auto", false);
    source.failed = item.value("failed", false);
    source.archive = QByteArray::fromStdString(item.value("archive", ""));
    source.count = item.value("count", 0);
    source.updated = item.value("updated", qint64(0));
    source.attempted = item.value("attempted", qint64(0));
    const int h = item.value("hours", 0);
    if ((h == 1 || h == 6 || h == 12 || h == 24 || h == 72) && !source.url.isEmpty())
        source.hours = h;
    return source;
}

#include "subscription_library.inc"

void Window::restoreSubscriptions(const Json& state) {
    subscriptions.clear();
    activeSubscription = -1;
    cachedAccount = {};
    if (!accountSource && loggedIn() && state.contains("accountCache")) {
        // As with manual entries, a partial read must block the next profile
        // write instead of silently discarding an otherwise usable archive.
        cachedAccount = Entry::read(state.at("accountCache"));
        if (cachedAccount.archive.isEmpty())
            throw std::runtime_error("账号快照缺失");
    }
    const int current = state.value("activeSubscription", -1);
    auto list = state.find("subscriptions");
    if (list != state.end() && list->is_array()) {
        // Skipping an unreadable item would silently delete it on the next
        // settings save. Let loadProfile roll back the whole partial restore.
        for (size_t i = 0; i < list->size(); ++i) {
            auto entry = Entry::read(list->at(i));
            if (current == int(i) && !accountSource && ready()) {
                activeSubscription = int(subscriptions.size());
                entry.count = data.files.count;
                entry.updated = updated;
                entry.url = subscription;
                entry.archive.clear();
            } else if (entry.archive.isEmpty())
                throw std::runtime_error("订阅快照缺失");
            subscriptions.append(std::move(entry));
        }
    }
    // Legacy profiles have exactly one manual source, possibly alongside an
    // account session. The account's own nodes are never imported into this list.
    if (!accountSource && ready() && activeSubscription < 0) {
        Entry entry;
        entry.name = uniqueTitle(subscriptions, titleFor(subscription, {}));
        entry.url = subscription;
        entry.count = data.files.count;
        entry.updated = updated;
        activeSubscription = int(subscriptions.size());
        subscriptions.append(std::move(entry));
    }
}

void Window::rememberSubscription() {
    if (activeSubscription < 0 || accountSource || !ready())
        return;
    auto& previous = subscriptions[activeSubscription];
    previous.group = groupName;
    previous.choice = choice;
    previous.pinned = explicitChoice;
    previous.selectionExpired = selectionExpired;
    previous.automatic = autoOn;
    previous.simple = simple;
    if (previous.archive.isEmpty())
        previous.capture(data);
}

void Window::openCachedAccount() {
    if (busy || ending || connected() || !loggedIn() || accountSource || cachedAccount.archive.isEmpty())
        return;
    if (!confirm(this, "使用账号缓存",
                 "将载入此前保存的账号节点和分流规则，不会验证当前套餐状态。请按需重新同步。"))
        return;
    task([this, saved = cachedAccount] {
        auto result = saved.open(true);
        return [this, result = std::move(result)]() mutable {
            result.token = data.token;
            accept(std::move(result), true, {}, {}, {}, true);
        };
    });
}

bool Window::saveSubscriptions(QList<Entry> next, int current) {
    const auto previous = std::exchange(subscriptions, std::move(next));
    const int original = std::exchange(activeSubscription, current);
    if (save())
        return true;
    subscriptions = previous;
    activeSubscription = original;
    return false;
}

bool Window::applySubscription(QList<Entry> next, int index, account::Result result, bool same, bool warm) {
    if (connected() || ending)
        return false;
    const bool unchanged =
        same && ready() && result.files.yaml == data.files.yaml && result.routing == data.routing;
    const auto old =
        std::make_tuple(subscription, updated, accountSource, choice, groupName, autoOn, explicitChoice, selectionExpired, simple,
                        lastConnection, interrupted, allowLoginTun, cachedAccount);
    if (accountSource && loggedIn() && ready() && index >= 0) {
        Entry snapshot;
        snapshot.capture(data, true);
        snapshot.group = groupName;
        snapshot.choice = choice;
        snapshot.pinned = explicitChoice;
        snapshot.selectionExpired = selectionExpired;
        snapshot.automatic = autoOn;
        snapshot.simple = simple;
        snapshot.updated = updated;
        cachedAccount = std::move(snapshot);
    }
    result.token = data.token;
    result.plan = data.plan;
    result.expire = data.expire;
    result.resetAt = data.resetAt;
    result.resetDays = data.resetDays;
    result.usageAt = data.usageAt;
    result.used = data.used;
    result.left = data.left;
    result.quotaUsed = data.quotaUsed;
    result.quotaTotal = data.quotaTotal;
    result.quotaRemainingPercent = data.quotaRemainingPercent;
    accountSource = false;
    if (index >= 0) {
        next[index].count = result.files.count;
        next[index].archive.clear();
    }
    const Entry entry = next.value(index);
    subscription = entry.url;
    updated = entry.updated;
    if (!same) {
        lastConnection.clear();
        interrupted.clear();
        allowLoginTun = false;
        choice = entry.choice;
        groupName = entry.group;
        explicitChoice = entry.pinned;
        selectionExpired = entry.selectionExpired;
        autoOn = entry.automatic;
        simple = entry.simple;
    }
    if (result.routing.empty())
        simple = false;
    auto previous = std::exchange(data, std::move(result));
    if (!saveSubscriptions(std::move(next), index)) {
        data = std::move(previous);
        std::tie(subscription, updated, accountSource, choice, groupName, autoOn, explicitChoice, selectionExpired, simple,
                 lastConnection, interrupted, allowLoginTun, cachedAccount) = old;
        if (page != Import && page != Login)
            render(page);
        return false;
    }
    if (!unchanged) {
        cancelMeasure();
        engine.stop();
        running = false;
        stats = {};
        history.clear();
        filter.clear();
        information.clear();
        const bool alreadyExpired = selectionExpired;
        indexNodes();
        if (selectionExpired && !alreadyExpired)
            save(); // Persist the re-selection requirement for this source.
    }
    log(index < 0 ? "已删除本地订阅"
                  : QString("已载入订阅，可用节点 %1 个，跳过 %2 条").arg(data.files.count).arg(data.skipped));
    render(!ready() ? Profile : page == Import || page == Login ? Home : page);
    if (warm && ready() && !running)
        launch(false);
    return true;
}

void Window::importData(QString text, QString file, QString name, int replace) {
    if (profileBlocked) {
        notify("请先在订阅管理中重新读取本机档案");
        return;
    }
    if (busy || ending)
        return;
    if (looksLikeAddress(name)) {
        notify("请将链接填入配置内容，订阅名称中请勿填写地址或凭据。");
        return;
    }
    // A one-line file holding a subscription address needs the same consent as a pasted URL.
    if (!file.isEmpty()) {
        QFile input(file);
        if (input.size() <= 4099 && input.open(QIODevice::ReadOnly)) {
            const auto candidate = QString::fromUtf8(input.read(4100)).trimmed();
            if (candidate.startsWith("https://", Qt::CaseInsensitive) && !candidate.contains('\n')) {
                text = candidate;
                file.clear();
            }
        }
    }
    text = text.trimmed();
    if (text.isEmpty() && file.isEmpty()) {
        notify("请输入标准配置或订阅地址");
        return;
    }
    const QString url =
        text.startsWith("https://", Qt::CaseInsensitive) && !text.contains('\n') ? text : QString{};
    int index = replace;
    for (int i = 0; i < subscriptions.size(); ++i) {
        const auto& saved = subscriptions.at(i);
        if ((!url.isEmpty() && url == saved.url) || (!file.isEmpty() && file == saved.file)) {
            if (replace >= 0 && replace != i) {
                notify("该来源已保存在其他订阅中");
                return;
            }
            index = i;
            break;
        }
    }
    // Adding while connected must never overwrite the running source. Explicit
    // updates still use the existing confirmation and disconnect flow.
    const bool active = index >= 0 && index == activeSubscription;
    if (replace < 0 && connected() && active) {
        notify(ui::caption("这是当前订阅。如需刷新，请展开当前订阅并点「更新」。"));
        return;
    }
    const bool activate = replace < 0 ? !connected() : active;
    auto entry = subscriptions.value(index);
    entry.snapshot = false;
    entry.mergedFrom.clear();
    entry.file = file;
    entry.url = url;
    if (url.isEmpty())
        entry.hours = 0;
    if (!name.simplified().isEmpty() || entry.name.isEmpty())
        entry.name = uniqueTitle(subscriptions, name.simplified().isEmpty() ? titleFor(url, file) : name, index);
    QString question;
    if (!url.isEmpty())
        question = "将从 " + QUrl(url).host() + " 获取订阅。请确认地址可信。";
    if (index >= 0)
        question += "更新已保存的「" + subscriptions.at(index).name + "」。";
    else if (activate && ready())
        question += "将添加并切换到「" + entry.name + "」，原配置仍可从订阅列表或账号恢复。";
    if (!activate && connected() && !question.isEmpty())
        question += ui::caption("保存后不切换订阅，当前连接保持不变。");
    if (activate && connected())
        question += "校验成功后将断开当前连接，请按需手动重新连接。";
    if (!question.isEmpty() && !confirm(this, index < 0 ? "导入订阅" : "更新订阅", question))
        return;
    fetchSubscription(std::move(entry), text, index, activate, false);
}

void Window::updateSubscription(int index, bool automatic) {
    if (busy || ending || index < 0 || index >= subscriptions.size())
        return;
    const auto item = subscriptions.at(index);
    const bool active = index == activeSubscription;
    if (item.url.isEmpty() && item.file.isEmpty()) {
        if (automatic)
            return;
        bool ok = false;
        auto text = QInputDialog::getMultiLineText(this, "更新订阅", "粘贴新的配置或 HTTPS 订阅地址", {}, &ok);
        if (ok)
            importData(text, {}, item.name, index);
        return;
    }
    if (!automatic) {
        const auto source = item.url.isEmpty() ? QFileInfo(item.file).fileName() : QUrl(item.url).host();
        auto message = "从 " + source + " 更新「" + item.name + "」？更新失败会保留上次可用配置。";
        if (active && connected())
            message += "更新成功后将断开当前连接，请按需手动重新连接。";
        if (!confirm(this, "更新订阅", message))
            return;
    }
    fetchSubscription(item, {}, index, active, automatic);
}

void Window::fetchSubscription(Entry item, QString text, int index, bool activate, bool automatic) {
    const bool same = index >= 0 && index == activeSubscription;
    const bool replacing = index >= 0 || ready();
    const bool flat = same ? simple : item.simple;
    if (automatic)
        subscriptionRefreshPending = true;
    // A background fetch must not replace a source that was edited, removed or
    // activated during the request, or interrupt a newly opened local listener.
    auto current = [this, automatic, index, activate, item, flat] {
        if (!automatic)
            return true;
        subscriptionRefreshPending = false;
        if (busy || quitting || index < 0 || index >= subscriptions.size() ||
            (activeSubscription == index) != activate || (activate && (connected() || running || page != Home)))
            return false;
        const auto& now = subscriptions.at(index);
        return (activate ? simple : now.simple) == flat &&
               now.url == item.url && now.name == item.name && now.updated == item.updated &&
               now.attempted == item.attempted && now.hours == item.hours;
    };
    const auto testRoot = !network ? QString{} : testProfilePath.isEmpty() ? QDir::tempPath()
                                                                         : QFileInfo(testProfilePath).absolutePath();
    task(
        [this, item, text, index, activate, automatic, current, same, flat, net = network, savedPort = port,
         exclusions = terms, checkPolicy = policy, unified = unifiedDelay, core = chosenCore(), opts = runtime,
         replacing, testRoot]() mutable -> Done {
            auto result = !item.file.isEmpty()  ? account::importFile(item.file.toStdWString())
                          : !item.url.isEmpty() ? account::subscribe(item.url.toStdWString(), net)
                                                : account::importText(text.toStdString());
            if (!result.files.count)
                throw std::runtime_error(result.issue.empty() ? "未取得可用节点" : mx::narrow(result.issue));
            if (replacing) {
                // Run the actual core's configuration check in isolation, before
                // overwriting a usable snapshot or dropping the active connection.
                auto excluded = filteredNames(result, exclusions, flat);
                ml::Engine verifier;
                if (!testRoot.isEmpty())
                    verifier.setTestCoreHome(testRoot.toStdWString());
                verifier.setCore(core);
                verifier.start(result.files.yaml, savedPort, "rule", false, flat ? Json::object() : result.routing,
                               {}, true, excluded, unified, {}, checkPolicy, {}, true, opts);
            }
            item.usage = std::move(result.subscriptionUsage);
            if (!activate || index >= 0)
                item.capture(result);
            item.updated = item.attempted = QDateTime::currentMSecsSinceEpoch();
            item.failed = false;
            return [this, item = std::move(item), result = std::move(result), index, activate, automatic, same,
                    current]() mutable {
                if (!current())
                    return;
                auto apply = [this, item = std::move(item), result = std::move(result), index, same, activate,
                              automatic]() mutable {
                    if (activate)
                        rememberSubscription();
                    const auto original = subscriptions.value(index);
                    const bool changed = index >= 0 && !original.archive.isEmpty() && original.archive != item.archive;
                    auto next = subscriptions;
                    const int selected = index < 0 ? int(next.size()) : index;
                    if (automatic && !activate) {
                        // A user can switch to this entry, pick a node and switch
                        // back during the download. Only the snapshot is ours.
                        auto& saved = next[index];
                        saved.archive = std::move(item.archive);
                        saved.usage = std::move(item.usage);
                        saved.count = item.count;
                        saved.updated = item.updated;
                        saved.attempted = item.attempted;
                        saved.failed = item.failed;
                    } else if (index < 0)
                        next.append(std::move(item));
                    else
                        next[index] = std::move(item);
                    if (activate) {
                        if (applySubscription(std::move(next), selected, std::move(result), same, !automatic) && changed)
                            SubscriptionLibrary::save(*this,original,false);
                        return;
                    }
                    if (!saveSubscriptions(std::move(next), activeSubscription))
                        return;
                    if (changed)
                        SubscriptionLibrary::save(*this,original,false);
                    log(index < 0 ? "已添加订阅，当前配置保持不变" : "已更新非当前订阅，当前配置保持不变");
                    if (page == Profile || (!automatic && page == Import))
                        render(Profile);
                    if (!automatic)
                        notify(ui::caption(index < 0 ? "已添加订阅，当前连接保持不变。" : "订阅已更新"));
                };
                if (activate && connected())
                    disconnectCore(std::move(apply));
                else
                    apply();
            };
        },
        [this, current, index, automatic](QString error) {
            if (!current())
                return;
            if (index >= 0) {
                auto next = subscriptions;
                next[index].failed = true;
                next[index].attempted = QDateTime::currentMSecsSinceEpoch();
                saveSubscriptions(std::move(next), activeSubscription);
                log("订阅更新失败，保留上次可用配置", Level::Warning);
                if (page == Profile)
                    render(Profile);
            }
            if (!automatic)
                notify((index < 0 ? QString("导入失败。") : QString("更新失败，已保留上次可用配置。")) + error);
        },
        !automatic);
}

void Window::refreshDueSubscription() {
    if (subscriptions.isEmpty() || busy || subscriptionRefreshPending || quitting || ending ||
        QApplication::activeModalWidget() || loginRetry.isActive())
        return;
    const auto now = QDateTime::currentMSecsSinceEpoch();
    if (now < nextSubscriptionCheck && nextSubscriptionCheck - now <= 60000)
        return;
    nextSubscriptionCheck = now + 60000;
    for (int i = 0; i < subscriptions.size(); ++i) {
        if (!subscriptions.at(i).due(now))
            continue;
        if (i == activeSubscription && (running || connected() || page != Home))
            continue;
        updateSubscription(i, true);
        break;
    }
}

void Window::switchSubscription(int index, bool removePrevious) {
    if (busy || ending || index == activeSubscription || index < 0 || index >= subscriptions.size())
        return;
    const auto item = subscriptions.at(index);
    if (!removePrevious && connected() &&
        !confirm(this, "切换订阅", "将断开当前连接并切换到「" + item.name + "」。请按需手动重新连接。"))
        return;
    task([this, item, index, removePrevious, core = chosenCore(), opts = runtime] {
        auto result = item.open();
        // Validate the destination with this machine's current core and policy
        // before interrupting an existing connection or local listener.
        if (running) {
            auto excluded = filteredNames(result, terms, item.simple);
            ml::Engine verifier;
            verifier.setCore(core);
            verifier.start(result.files.yaml, port, mode.toStdString(), false,
                           item.simple ? Json::object() : result.routing, item.group.toStdString(), true, excluded,
                           unifiedDelay, result.nodeDns, policy, result.mainGroup, true, opts);
        }
        return [this, index, removePrevious, result = std::move(result)]() mutable {
            auto apply = [this, index, removePrevious, result = std::move(result)]() mutable {
                if (!removePrevious)
                    rememberSubscription();
                auto next = subscriptions;
                int selected = index;
                if (removePrevious) {
                    if (activeSubscription < index)
                        --selected;
                    next.removeAt(activeSubscription);
                }
                applySubscription(std::move(next), selected, std::move(result), false, true);
            };
            if (connected())
                disconnectCore(std::move(apply));
            else
                apply();
        };
    });
}

void Window::deleteSubscription(int index) {
    if (busy || ending || index < 0 || index >= subscriptions.size())
        return;
    const bool active = index == activeSubscription;
    const int other = index == 0 ? 1 : 0;
    auto message = "从本机删除「" + subscriptions.at(index).name + "」？原始文件和服务端订阅不受影响。"
                   "独立快照和旧版本仍保留，可在「备份与历史」单独删除。";
    if (active && connected())
        message += "这会断开当前连接。";
    if (active && subscriptions.size() > 1)
        message += "将切换到「" + subscriptions.at(other).name + "」。";
    if (!confirm(this, "删除订阅", message))
        return;
    if (!active) {
        auto next = subscriptions;
        next.removeAt(index);
        if (saveSubscriptions(std::move(next), activeSubscription - (activeSubscription > index ? 1 : 0)))
            render(Profile);
    } else if (subscriptions.size() > 1) {
        switchSubscription(other, true);
    } else {
        auto clear = [this] { applySubscription({}, -1, {}, false, false); };
        if (connected())
            disconnectCore(clear);
        else
            clear();
    }
}

void Window::chooseSubscriptionFile(const QString& name) {
    const auto file = QFileDialog::getOpenFileName(
        this, "导入本地订阅", {},
        "所有支持的配置 (*.yaml *.yml *.json *.txt *.conf);;Mihomo / Clash (*.yaml *.yml);;"
        "sing-box JSON (*.json);;订阅文本 (*.txt *.conf)");
    if (!file.isEmpty())
        importData({}, file, name);
}

void Window::profile(QVBoxLayout* body) {
    if (profileBlocked) {
        body->addWidget(label("本机档案读取失败，已暂停保存", "h3"));
        body->addWidget(label("请检查文件占用、目录权限和当前 Windows 账号，然后重新读取。"
                              "如档案无法恢复且需要重新开始，请先退出程序，将数据目录中的 profile.dpapi "
                              "移到其他目录备份，再启动 MaoLink。", "muted", true));
        body->addWidget(button("重新读取", [this] {
            if (busy || ending)
                return;
            if (!loadProfile()) {
                notify("仍无法读取档案，已保留原文件");
                return;
            }
            render(Profile);
            notify("本机档案已恢复，可手动连接");
        }, "primary", "RefreshCw", "retryProfile"));
        body->addWidget(button("打开数据目录", [this] {
            try {
                if (QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(profilePath()).absolutePath())))
                    return;
            } catch (...) {
            }
            notify("无法打开本机数据目录，请检查目录权限");
        }, "subtle", "FolderOpen", "openProfileFolder"));
        return;
    }
    const bool first = !hasSubscription();
    const bool accountSelected = accountActive();
    auto card = surface("card");
    card->setObjectName("subscriptionLibrary");
    body->addWidget(card);
    auto layout = column(card, 10, 12, 12);
    auto header = row(nullptr, 8, 10, 0);
    layout->addLayout(header);
    if (first) {
        auto welcome = label("添加第一份订阅", "h3");
        welcome->setObjectName("subscriptionWelcome");
        header->addWidget(welcome);
    } else {
        header->addWidget(label("订阅列表", "h3"));
        header->addWidget(label(QString::number(subscriptions.size() + int(loggedIn())), "chip"));
    }
    header->addStretch();
    auto paste = button("链接或粘贴", [this] { render(Import); }, "primary", "Link2", "addSubscription");
    auto shortcut = new QShortcut(QKeySequence::Paste, card, this, &Window::pasteSubscription);
    shortcut->setAutoRepeat(false);
    paste->setText(paste->text() + "   " + shortcut->key().toString(QKeySequence::NativeText));
    paste->setToolTip(ui::caption("按 Ctrl+V 粘贴订阅链接或配置"));
    header->addWidget(paste);
    header->addWidget(button(
        "本地文件", [this] { chooseSubscriptionFile(); }, "subtle", "FileUp", "addSubscriptionFile"));
    auto tools = row(nullptr, 6, 10, 0);
    layout->addLayout(tools);
    tools->addStretch();
    if (subscriptions.size() + int(SubscriptionLibrary::haveAccountNodes(*this)) >= 2)
        tools->addWidget(button("合并订阅", [this] { SubscriptionLibrary::merge(*this); },
                                "text", "Layers3", "mergeSubscriptions"));
    tools->addWidget(button("备份与历史", [this] { SubscriptionLibrary::history(*this); },
                            "text", "Clock3", "subscriptionHistory"));

    // Every source has a compact summary. Its management controls and any active
    // configuration belong to the same row, so they cannot appear under another source.
    auto entry = [&](int index, const QString& glyph, const QString& title, const QString& summary) {
        const bool account = index < 0;
        const bool active = account ? accountSelected : !accountSelected && index == activeSubscription;
        const auto key = QString::number(index);
        auto block = surface(active ? "band" : "");
        block->setObjectName(account ? "subscriptionAccount" : "subscriptionEntry" + key);
        block->setProperty("active", active);
        if (!active)
            layout->addWidget(rule());
        layout->addWidget(block);
        auto stack = column(block, 10, 10, active ? 12 : 4);
        auto top = row(nullptr, 8);
        stack->addLayout(top);
        top->addWidget(dataTitleBlock(glyph, title, summary), 1);
        if (active) {
            auto badge = label(ui::caption("当前订阅"), "ok");
            badge->setObjectName("currentSubscription");
            top->addWidget(badge, 0, Qt::AlignVCenter);
        } else if (!account) {
            top->addWidget(button(
                "切换", [this, index] { switchSubscription(index); }, "subtle", {}, "useSubscription" + key));
        }
        auto toggle = button("展开", {}, "text", "ChevronRight",
                             account ? "toggleAccount" : "toggleSubscription" + key);
        toggle->setCheckable(true);
        toggle->setAccessibleName(ui::caption("展开") + " " + title);
        top->addWidget(toggle);
        if (account && loggedIn())
            stack->addWidget(accountPlan());
        if (!account) {
            const auto& plan = subscriptions.at(index);
            const auto usage = plan.usageSummary();
            if (!usage.isEmpty())
                stack->addWidget(label(usage, plan.usageWarning() ? "warning" : "muted", true));
        }
        auto panel = new QWidget;
        panel->setObjectName(account ? "accountDetails" : "subscriptionDetails" + key);
        stack->addWidget(panel);
        panel->hide();
        connect(toggle, &QPushButton::toggled, panel, [this, panel, toggle, account, title](bool open) {
            if (account)
                accountExpanded = open;
            panel->setVisible(open);
            toggle->setText(ui::caption(open ? "收起" : "展开"));
            toggle->setAccessibleName(toggle->text() + " " + title);
            const auto arrow = open ? "ChevronDown" : "ChevronRight";
            toggle->setProperty("themeIcon", arrow);
            toggle->setIcon(icon(arrow, "#6555ed", 16));
        });
        if (account && accountExpanded)
            toggle->setChecked(true);
        return column(panel, 10);
    };

    auto accountEntry = [&] {
        const auto& provider = ml::maomaoyun();
        const auto title = QString::fromStdWString(std::wstring(provider.name()));
        const auto features = provider.capabilities();
        const auto summary = !loggedIn()        ? ui::caption("登录订阅")
                             : !accountSelected ? ui::caption("已登录")
                             : !ready()         ? ui::caption("暂无可用节点，请同步配置")
                                                : ui::caption("%1 个节点").arg(data.files.count);
        auto panel = entry(-1, "Cat", title, summary);
        auto actions = row(nullptr, 7);
        panel->addLayout(actions);
        auto whenIdle = [this](QPushButton* action) {
            action->setEnabled(!connected());
            if (connected())
                action->setToolTip(ui::caption("请先断开连接"));
            return action;
        };
        if (accountSelected) {
            if (features.services)
                actions->addWidget(button(
                    "服务中心", [this] { navigate(Service); }, "text", "WalletCards", "accountService"));
            if (features.devices)
                actions->addWidget(button(
                    "我的设备", [this] { navigate(Devices); }, "text", "Smartphone", "accountDevices"));
            actions->addStretch();
            actions->addWidget(button("退出账号", [this] { logout(); }, "text", "LogOut", "accountLogout"));
        } else {
            const auto hint = loggedIn() ? "已登录，当前显示上次同步的套餐用量" : "登录账号，同步节点和分流规则";
            actions->addWidget(label(ui::caption(hint), "muted", true), 1);
        }
        if (loggedIn() && !accountSelected) {
            actions->addWidget(button("退出账号", [this] { logout(); }, "text", "LogOut", "accountLogout"));
            if (!cachedAccount.archive.isEmpty()) {
                auto open = whenIdle(button(
                    "使用缓存", [this] { openCachedAccount(); }, "text", {}, "useAccountCache"));
                if (!connected() && cachedAccount.updated > 0)
                    open->setToolTip(
                        "切回本机保存的账号配置  " +
                        QDateTime::fromMSecsSinceEpoch(cachedAccount.updated).toString("yyyy-MM-dd HH:mm"));
                actions->addWidget(open);
            }
        } else if (features.login) {
            actions->addWidget(whenIdle(button(
                accountSelected ? "重新登录" : "登录导入", [this] { render(Login); },
                accountSelected ? "text" : "subtle", "UserRound", "accountLogin")));
        }
        if (loggedIn() && features.sync)
            actions->addWidget(whenIdle(button(
                accountSelected ? "同步配置" : "同步并切换", [this] { sync(); }, "subtle", "RefreshCw",
                "accountSync")));
        if (accountSelected)
            subscriptionDetails(panel);
    };

    // Pin the selected source without reordering the saved indices or update schedules.
    if (accountSelected)
        accountEntry();
    QList<int> order;
    if (!accountSelected && activeSubscription >= 0 && activeSubscription < subscriptions.size())
        order.append(activeSubscription);
    for (int i = 0; i < subscriptions.size(); ++i)
        if (accountSelected || i != activeSubscription)
            order.append(i);
    for (int i : order) {
        const auto& item = subscriptions.at(i);
        const auto key = QString::number(i);
        const auto glyph = !item.url.isEmpty() ? "Link2" : !item.file.isEmpty() ? "FileText" : "Clipboard";
        const auto source = item.snapshot          ? QString("独立快照")
                            : !item.url.isEmpty()   ? QString("HTTPS")
                            : !item.file.isEmpty() ? ui::caption("本地文件")
                                                   : ui::caption("粘贴导入");
        auto summary = source + "   ·   " + ui::caption("%1 个节点").arg(item.count);
        if (item.updated > 0)
            summary += "   ·   " + QDateTime::fromMSecsSinceEpoch(item.updated).toString("MM-dd HH:mm");
        auto panel = entry(i, glyph, item.name, summary);
        if (!item.url.isEmpty()) {
            const ml::plan::Usage plan(item.usage);
            QStringList detail;
            if (plan.used >= 0)
                detail << "已用 " + plan.bytes(plan.used);
            if (plan.expiry > 0)
                detail << QDateTime::fromMSecsSinceEpoch(plan.expiry).toString("到期时间 yyyy-MM-dd HH:mm");
            detail << (plan.summary().isEmpty() ? "服务商未提供套餐信息" : "套餐信息随订阅更新");
            panel->addWidget(label(detail.join("  ·  "), "muted", true));
        }
        auto actions = row(nullptr, 6);
        panel->addLayout(actions);
        if (!item.url.isEmpty()) {
            auto host = label(QUrl(item.url).host(), "muted");
            host->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
            host->setToolTip(host->text().toHtmlEscaped());
            actions->addWidget(host, 1);
            auto interval = new QComboBox;
            interval->setObjectName("subscriptionHours" + key);
            interval->setAccessibleName(ui::caption("自动更新间隔"));
            interval->setToolTip(
                ui::caption("自动更新仅在应用运行时执行。当前订阅会等内核停止并回到连接概览后更新。"));
            interval->setFixedWidth(128);
            for (int hours : {0, 1, 6, 12, 24, 72})
                interval->addItem(hours ? ui::caption("每 %1 小时").arg(hours) : ui::caption("手动更新"), hours);
            interval->setCurrentIndex(interval->findData(item.hours));
            connect(interval, &QComboBox::activated, interval, [this, i, interval](int selected) {
                auto next = subscriptions;
                next[i].hours = interval->itemData(selected).toInt();
                if (!saveSubscriptions(std::move(next), activeSubscription))
                    interval->setCurrentIndex(interval->findData(subscriptions.at(i).hours));
                else
                    nextSubscriptionCheck = 0;
            });
            actions->addWidget(interval);
        } else {
            actions->addStretch();
        }
        actions->addWidget(button("备份", [this, i] { SubscriptionLibrary::backup(*this,i); },
                                  "text", {}, "backupSubscription" + key));
        if (!item.mergedFrom.isEmpty())
            actions->addWidget(button("重新合并", [this, i] { SubscriptionLibrary::refresh(*this,i); },
                                      "text", "RefreshCw", "refreshMerge" + key));
        else
            actions->addWidget(button(
                item.snapshot ? "重新粘贴" : "更新", [this, i] { updateSubscription(i); }, "text", "RefreshCw", "updateSubscription" + key));
        actions->addWidget(button(
            "重命名",
            [this, i] {
                bool ok = false;
                auto name = QInputDialog::getText(this, "重命名订阅", "订阅名称（最多 64 字）", QLineEdit::Normal,
                                                  subscriptions.at(i).name, &ok)
                                .simplified();
                if (!ok)
                    return;
                if (name.isEmpty() || name.size() > 64 || looksLikeAddress(name) ||
                    name != uniqueTitle(subscriptions, name, i)) {
                    notify("请填写 1 至 64 字且不重复的名称，请勿填写地址或凭据。");
                    return;
                }
                auto next = subscriptions;
                next[i].name = name;
                if (saveSubscriptions(std::move(next), activeSubscription))
                    render(Profile);
            },
            "text", {}, "renameSubscription" + key));
        auto remove =
            button("", [this, i] { deleteSubscription(i); }, "text", "Trash2", "deleteSubscription" + key);
        remove->setToolTip(ui::caption("删除订阅"));
        remove->setAccessibleName(ui::caption("删除") + " " + item.name);
        remove->setFixedWidth(32);
        actions->addWidget(remove);
        if (item.failed)
            panel->addWidget(label(ui::caption("上次更新失败，已保留可用配置。"), "warning", true));
        if (!accountSelected && i == activeSubscription)
            subscriptionDetails(panel);
    }
    if (!accountSelected)
        accountEntry();
}
