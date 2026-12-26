#include "window.hpp"
#include "service_mode.hpp"
#include "groups.hpp"
using namespace ui;

namespace {
QString optionsPath() {
    return local::dataDir() + "/network-options.dpapi";
}
QVBoxLayout* section(QVBoxLayout* parent) {
    auto* card = surface();
    parent->addWidget(card);
    return column(card, 10, 14, 12);
}
} // namespace

ml::CoreImage Window::chosenCore() const {
    if (developerOptions && useConcord)
        return ml::CoreImage::concord();
    if (!network && ml::serviceMode::enabled())
        return {};
    return installed;
}
QString Window::coreName() const {
    const auto image = chosenCore();
    return running ? (image.isConcord() ? "Concord " : "Mihomo ") + activeCore : image.label();
}
void Window::setDevelopment(bool enabled, bool concord) {
    concord = enabled && concord;
    const bool switching = concord != useConcord;
    auto reset = [this](QString message) {
        render(Settings);
        notify(message);
    };
    if (switching && (busy || connected() || checking || ml::serviceMode::operationPending())) {
        reset("请先断开连接并等待当前操作完成，再切换内核");
        return;
    }
    if (switching && running &&
        !confirm(this, "切换内核", "切换需要停止预热内核。正在使用本地端口的应用会断开，继续吗？")) {
        render(Settings);
        return;
    }
    auto commit = [this, enabled, concord, switching, reset] {
        if (!network) {
            QSettings prefs(local::dataDir() + "/appearance.ini", QSettings::IniFormat);
            prefs.setValue("developerOptions", enabled);
            if (concord)
                prefs.setValue("coreBackend", "concord");
            else
                prefs.remove("coreBackend");
            prefs.sync();
            if (prefs.status() != QSettings::NoError) {
                reset("开发者选项保存失败");
                return;
            }
        }
        developerOptions = enabled;
        useConcord = concord;
        if (switching) {
            engine.setCore(chosenCore());
            delays.clear();
            autoInfo.clear();
            log("已切换到 " + coreName());
        }
        render(Settings);
        if (switching)
            notify("下次连接将使用 " + coreName());
    };
    auto apply = [this, switching, commit] {
        if (switching && running)
            disconnectCore(commit, StopReason::Restart);
        else
            commit();
    };
    if (!switching || !concord || !ready()) {
        apply();
        return;
    }
    // Check a developer backend before giving up the working warm-up session.
    task([this, apply] {
        ml::Engine verifier;
        verifier.setCore(ml::CoreImage::concord());
        verifier.start(data.files.yaml, port, mode.toStdString(), false,
                       simple ? Json::object() : data.routing, groupName.toStdString(), true,
                       simple ? std::set<std::string>{} : excludedNames(terms), unifiedDelay,
                       data.nodeDns, policy, data.mainGroup, true, runtime);
        return apply;
    }, [reset](QString error) { reset("未切换内核。" + error); });
}
void Window::loadRuntime() {
    try {
        runtime = ml::RuntimeOptions::from(local::read(optionsPath()));
    } catch (...) {
        log("无法读取网络设置，已使用默认值", Level::Warning);
    }
}
bool Window::storeRuntime(const ml::RuntimeOptions& next) {
    try {
        const auto saved = next.serialize();
        const auto normalized = ml::RuntimeOptions::from(saved);
        if (!network)
            local::write(optionsPath(), saved);
        runtime = normalized;
        return true;
    } catch (const std::runtime_error& e) {
        notify(QString::fromUtf8(e.what()));
    } catch (...) {
        notify("网络设置保存失败，原设置已保留");
    }
    return false;
}

void Window::advanced(QVBoxLayout* body) {
    auto* run = section(body);
    run->addWidget(ui::serviceModeControls(
        [this] { return busy || connected(); }, bool(network),
        [this](Done proceed) {
            if (!running) {
                proceed();
                return;
            }
            if (confirm(this, "停止预热内核", "切换运行模式需要停止预热内核。正在使用本地端口的应用会断开，继续吗？"))
                disconnectCore([this, proceed] {
                    QPointer<QWidget> former = content;
                    proceed();
                    // A successful selection already refreshed the window. An asynchronous
                    // install still needs to clear the old warm-up status and stop button.
                    if (page == Settings && former == content)
                        render(Settings);
                }, StopReason::Restart);
        },
        [this](bool removed, const QString& message) {
            if (removed)
                recordGuard(false);
            else if (!running && !busy)
                reconcileGuard();
            if (page == Settings && !busy)
                render(Settings);
            if (!message.isEmpty())
                notify(message);
        },
        [this] { return guardPending; }));
    auto* protection = section(body);
    auto* protectionRow = row();
    protection->addLayout(protectionRow);
    protectionRow->addWidget(titleBlock("Shield", "允许直连回退",
        connected() ? "请先断开连接再修改" : "开启后按常规路由转发，代理异常时可能暴露本机公网 IP"), 1);
    auto* fallback = optionSwitch("允许直连回退", "allowDirectFallback", runtime.allowDirectFallback, {});
    protectionRow->addWidget(fallback);
    fallback->setEnabled(!connected());
    connect(fallback, &QPushButton::clicked, fallback, [this, fallback](bool on) {
        fallback->setChecked(runtime.allowDirectFallback);
        if (busy || connected() || ml::serviceMode::operationPending()) {
            notify("请先断开连接并等待服务操作完成");
            return;
        }
        if (on && guardPending) {
            notify("请先解除现有网络保护，再允许直连回退");
            return;
        }
        if (!on && explicitChoice && ml::directTarget(choice.toStdString())) {
            notify("当前选中直连策略，请先选择一个代理节点");
            return;
        }
        if (on && !confirm(this, "允许直连回退", "启用后取消系统断网保护，按原路由模式转发。流量可能直接访问网站并暴露公网 IP。继续吗？"))
            return;
        auto next = runtime;
        next.allowDirectFallback = on;
        if (!storeRuntime(next))
            return;
        auto applied = [this, on] {
            refreshRoutingChoices();
            render(Settings);
            notify(on ? "已允许直连回退，恢复常规路由" : "已关闭直连回退，连接需要服务模式和全局代理");
        };
        // A warm listener may be using the opposite routing policy.
        if (running)
            disconnectCore(applied, StopReason::Restart);
        else
            applied();
    });
    if (!runtime.allowDirectFallback) {
        const bool service = !network && ml::serviceMode::enabled();
        protection->addWidget(label(service
            ? "连接时使用全局代理。内核异常退出时仍阻止直连，主动断开或退出应用可解除保护。"
            : "当前要求系统断网保护。点击连接时，可选择免安装的用户模式并允许直连回退，或使用服务保护。",
            service ? "tip" : "warning", true));
    }
    if (guardPending && !connected())
        protection->addWidget(label(guardConfirmed ? "网络保护仍在生效" : "保护状态待核对，请启动匹配版本的服务。",
                                    "warning", true));
    auto* unlock = button("解除网络保护", [this] {
        if (busy || connected() || !guardPending || network || ml::serviceMode::operationPending() ||
            !confirm(this, "解除网络保护", "解除后 Windows 可直接访问网络，可能暴露本地公网 IP。继续吗？"))
            return;
        disconnectCore();
    }, "subtle", "Shield", "releaseNetworkGuard");
    unlock->setVisible(guardPending && !connected());
    unlock->setEnabled(guardPending && !connected() && !network);
    protection->addWidget(unlock);

    auto* panel = section(body);
    const NetworkDraft original{runtime.ipv6, runtime.dnsOverride, runtime.servers.join(", "), runtime.nodeServers.join(", ")};
    const auto draft = networkDraft.value_or(original);
    auto* v6 = row();
    panel->addLayout(v6);
    v6->addWidget(titleBlock("Globe2", "IPv6", "允许内核解析 IPv6 地址，不更改 Windows 网卡设置"), 1);
    auto* enable6 = optionSwitch("IPv6", "runtimeIPv6", draft.ipv6, {});
    v6->addWidget(enable6);

    auto* dns = section(body);
    auto* bar = row();
    dns->addLayout(bar);
    bar->addWidget(titleBlock("Server", "DNS 覆写", "只影响内核，关闭后使用默认解析和订阅的节点 DNS"), 1);
    auto* fields = new QWidget;
    auto* form = column(fields, 7);
    auto* toggle =
        optionSwitch("DNS 覆写", "runtimeDNS", draft.dns, [fields](bool on) { fields->setVisible(on); });
    bar->addWidget(toggle);
    auto add = [&](const QString& title, const QString& name, const QString& initial, const QString& hint) {
        form->addWidget(label(title, "strong"));
        auto* edit = input(hint, {}, initial);
        edit->setMaxLength(4096);
        edit->setObjectName(name);
        edit->setAccessibleName(title);
        form->addWidget(edit);
        return edit;
    };
    auto* resolvers = add("常规 DNS", "dnsServers", draft.servers, "https://dns.alidns.com/dns-query");
    auto* node =
        add("节点域名 DNS（可选）", "dnsNodes", draft.nodes, "留空沿用账号专用解析或使用常规 DNS");
    form->addWidget(label("支持 IP、system、HTTPS 和 TLS。每栏最多 8 个地址，用逗号分隔。"
                          "系统 DNS 负责解析加密 DNS 的服务器名。",
                          "muted", true));
    if (!runtime.allowDirectFallback)
        form->addWidget(label("严格保护通过代理解析目标域名。常规 DNS 仅在允许直连回退时生效。", "tip", true));
    dns->addWidget(fields);
    fields->setVisible(draft.dns);
    auto remember = [=, this] {
        NetworkDraft current{enable6->isChecked(), toggle->isChecked(), resolvers->text(), node->text()};
        if (current.ipv6 == original.ipv6 && current.dns == original.dns &&
            current.servers == original.servers && current.nodes == original.nodes)
            networkDraft.reset();
        else
            networkDraft = current;
    };
    for (auto* box : {enable6, toggle})
        connect(box, &QPushButton::clicked, fields, remember);
    for (auto* edit : {resolvers, node})
        connect(edit, &QLineEdit::textChanged, fields, remember);
    panel->parentWidget()->setEnabled(!connected());
    dns->parentWidget()->setEnabled(!connected());
    auto* actions = row();
    body->addLayout(actions);
    actions->addWidget(label(connected() ? "断开连接后可保存更改"
                             : running   ? "保存后将重新启动本地内核"
                                         : "保存后下次启动内核时生效",
                             "muted", true),
                       1);
    actions->addWidget(button("撤销修改", [this] { networkDraft.reset(); render(Settings); }, "text", {}, "undoNetwork"));
    auto* apply = button(
        "保存 DNS 与 IPv6",
        [=, this] {
            if (busy || connected())
                return;
            auto next = runtime;
            next.ipv6 = enable6->isChecked();
            next.dnsOverride = toggle->isChecked();
            try {
                if (next.dnsOverride) {
                    next.servers = ml::parseResolvers(resolvers->text());
                    next.nodeServers = ml::parseResolvers(node->text());
                }
                next = ml::RuntimeOptions::from(next.serialize());
            } catch (const std::exception& e) {
                notify(QString::fromUtf8(e.what()));
                return;
            }
            if (ml::serviceMode::operationPending()) {
                notify("请等待服务操作完成后再保存");
                return;
            }
            if (next == runtime) {
                notify("设置没有变化");
                return;
            }
            if (running &&
                !confirm(this, "应用内核设置", "本地内核会重启，正在使用本地端口的应用可能短暂断开。继续吗？"))
                return;
            auto commit = [this, next] {
                if (!storeRuntime(next))
                    return;
                networkDraft.reset();
                delays.clear();
                autoInfo.clear();
                log("已保存 DNS 与 IPv6 设置");
                if (running)
                    disconnectCore([this] { launch(false); }, StopReason::Restart);
                else {
                    render(Settings);
                    notify("网络设置已保存，下次启动内核生效");
                }
            };
            if (!ready()) {
                commit();
                return;
            }
            const auto image = chosenCore();
            task(
                [this, next, image, commit] {
                    ml::Engine verifier;
                    verifier.setCore(image);
                    verifier.start(data.files.yaml, port, mode.toStdString(), false,
                                   simple ? Json::object() : data.routing, groupName.toStdString(), true,
                                   simple ? std::set<std::string>{} : excludedNames(terms), unifiedDelay,
                                   data.nodeDns, policy, data.mainGroup, true, next);
                    return commit;
                },
                [this](QString error) { notify("未更改设置和正在运行的内核。" + error); });
        },
        "primary", "Check", "saveNetwork");
    apply->setEnabled(!connected());
    actions->addWidget(apply);
}
