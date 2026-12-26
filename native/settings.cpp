#include "window.hpp"
#include "package.hpp"
#include "policy_editor.hpp"
#include "terminal.hpp"
#include "net_tools.hpp"
#include "preferences.hpp"

using namespace ui;
namespace {
using Json = mx::Json;
auto settingsItem(QString title, QString hint, QString glyph, QString id, Click click) {
    auto b = button("", std::move(click), "node", {}, id);
    b->setProperty("settingsTitle", title);
    b->setProperty("settingsHint", hint);
    b->setAccessibleName(ui::caption(title));
    b->setAccessibleDescription(ui::caption(hint));
    b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    b->setMinimumHeight(69);
    auto h = row(b, 5, 13, 9);
    auto block = titleBlock(glyph, title, hint);
    block->setAttribute(Qt::WA_TransparentForMouseEvents);
    h->addWidget(block, 1);
    auto arrow = label("");
    ui::setGlyph(arrow, "ChevronRight", 17);
    arrow->setAttribute(Qt::WA_TransparentForMouseEvents);
    h->addWidget(arrow);
    return b;
}
Json runtimeChanges(const Json& p) {
    Json j = Json::object();
    j["services"] = p.at("services");
    if (p.at("rulesEnabled") == true)
        for (auto& r : p.at("rules"))
            if (r.at("enabled") == true)
                j["rules"].push_back(r);
    if (p.at("landingEnabled") == true)
        j["landing"] = p.at("landings").at(p.at("landingIndex").get<size_t>());
    return j;
}
} // namespace

bool Window::hasEdits() const {
    return networkDraft || portDraft || (rulePanel && rulePanel->property("unsaved").toBool()) ||
           (landingPanel && landingPanel->property("unsaved").toBool());
}
bool Window::discardEdits() {
    return !hasEdits() || confirm(this, "尚未保存", "放弃当前页面的修改并离开？");
}
void Window::navigate(Page next) {
    if (busy || ending)
        return;
    QString anchor;
    switch (next) {
    case NetworkTools: anchor = "networkTools"; break;
    case Advanced: anchor = "settingsNetwork"; break;
    case CustomRules: anchor = "ruleEditor"; break;
    case Landing: anchor = "landingEditor"; break;
    case Traffic: anchor = "trafficPanel"; break;
    default: break;
    }
    if (!anchor.isEmpty())
        next = Settings;
    if (next == page && !anchor.isEmpty()) {
        auto* scroll = content->findChild<QScrollArea*>("settingsScroll");
        if (auto* target = content->findChild<QWidget*>(anchor); scroll && target)
            scroll->verticalScrollBar()->setValue(target->y() - 6);
    } else if (next != page && discardEdits()) {
        settingsAnchor = anchor;
        render(next);
    }
}
QString Window::settingsTitle(Page key) {
    switch (key) {
    case Connections:
        return "实时连接";
    case Service:
        return "服务中心";
    case Devices:
        return "我的设备";
    default:
        return {};
    }
}
void Window::aboutOptions(QVBoxLayout* body) {
    auto author = surface("card");
    author->setObjectName("authorInfo");
    auto line = row(author, 10, 14, 14);
    line->addWidget(dataTitleBlock("CircleUserRound", "DSQH(淡水千痕)", ui::caption("作者")), 1);
    const QUrl bilibili(QStringLiteral("https://space.bilibili.com/247027649"));
    auto visit = button(
        "bilibili 主页",
        [this, bilibili] {
            if (!QDesktopServices::openUrl(bilibili))
                notify(ui::caption("无法打开 bilibili 主页，请检查默认浏览器设置。"));
        },
        "primary", "ExternalLink", "authorBilibili");
    visit->setToolTip(bilibili.toString());
    visit->setAccessibleDescription(bilibili.toString());
    line->addWidget(visit);
    body->addWidget(author);
    body->addWidget(settingsItem("软件许可", "查看 MaoLink 和第三方组件的许可", "BookOpen", "licenses", [this] {
        auto path = ml::package::root() + "/licenses";
        if (!QDir(path).exists() || !QDesktopServices::openUrl(QUrl::fromLocalFile(path)))
            notify("请在完整发行包的 licenses 目录查看软件许可");
    }));
}

void Window::settings(QVBoxLayout* body, QVBoxLayout* header, QScrollArea* scroll) {
    // One continuous page. Section links stay visible while the cards scroll,
    // including when the user accesses the last group with a keyboard.
    scroll->setObjectName("settingsScroll");
    QStringList sections;
    QList<QLabel*> headings;
    auto section = [&](QString name) {
        if (!headings.isEmpty())
            body->addSpacing(6);
        auto heading = label(name, "h3");
        sections.append(name);
        headings.append(heading);
        body->addWidget(heading);
    };
    section("网络");
    headings.last()->setObjectName("settingsNetwork");
    body->addWidget(settingsItem("实时连接", "查看当前连接、节点、规则和流量", "Activity", "settings-connections",
                                 [this] { navigate(Connections); }));
    advanced(body);

    section("代理");
    proxySettings(body);
    if (!routingError.isEmpty())
        body->addWidget(label(routingError, "warning", true));
    if (!landingPanel)
        landingPanel = landingEditor(policy, [this](Json v) { savePolicy(std::move(v), true); },
                                     [this] { testLanding(); }, running && policy.at("landingEnabled") == true);
    body->addWidget(landingPanel);

    section("分流");
    if (effectiveMode() != "rule")
        body->addWidget(label(runtime.allowDirectFallback
                                  ? "保存自定义规则后，切换到规则模式即可生效。"
                                  : "严格保护固定使用全局代理。允许直连回退并选择规则模式后，分流规则才会生效。",
                              "tip", true));
    if (!rulePanel) {
        QStringList selectors;
        for (const auto& group : groups)
            selectors << QString::fromStdString(group.name);
        if (selectors.isEmpty() && !groupName.isEmpty() && ready())
            selectors << groupName;
        rulePanel = ruleEditor(policy, [this](Json v) { savePolicy(std::move(v), false); }, selectors, endpoints);
    }
    body->addWidget(rulePanel);

    section("常规");
    appearanceOptions(body);
    behaviorOptions(body);

    section("工具");
    body->addWidget(label("本机流量统计", "strong"));
    body->addWidget(traffic.page());
    body->addWidget(label("网络诊断与服务检测", "strong"));
    body->addWidget(ui::networkTools(port, running, bool(network), [this] {
        pollLink();
        return ui::CheckState{ready(), connected(), engine.running(), !runtime.allowDirectFallback,
                              guardConfirmed, guardPending, route == "system", useConcord, effectiveMode(), connectedAt,
                              groupName, selected(), healthLink};
    }));

    section("应用");
    auto dev = surface("card");
    auto line = row(dev, 10, 14, 12);
    line->addWidget(titleBlock("Cpu", "开发者选项", "显示内核切换、内核维护、日志级别和诊断导出"), 1);
    line->addWidget(optionSwitch("开发者选项", "developerOptions", developerOptions, [this](bool on) {
        setDevelopment(on, useConcord);
    }));
    body->addWidget(dev);
    if (developerOptions) {
        auto maintenance = surface("card");
        body->addWidget(maintenance);
        auto* tools = column(maintenance, 10, 14, 12);
        auto* choose = row();
        tools->addLayout(choose);
        choose->addWidget(titleBlock("Cpu", "代理内核", "默认使用 Mihomo。关闭开发者选项会恢复默认内核。"), 1);
        auto* options = segments({"Mihomo", "Concord"}, useConcord ? 1 : 0,
                                 [this](int index) { setDevelopment(true, index == 1); });
        options->setObjectName("coreChoice");
        options->setEnabled(!connected());
        choose->addWidget(options);
        if (connected())
            tools->addWidget(label("请先断开连接再切换内核", "muted"));
        if (useConcord)
            tools->addWidget(label(coreName() + "  ·  实验性支持，随应用更新。若订阅不兼容，请切回 Mihomo。", "muted", true));
        else {
            tools->addWidget(rule());
            coreControls(tools);
        }
    }
    body->addWidget(label("MaoLink " + QCoreApplication::applicationVersion() + "  ·  " + coreName(), "strong"));
    aboutOptions(body);
    applicationOptions(body);

    auto* bar = scroll->verticalScrollBar();
    auto* tabs = segments(sections, settingsSection, [this, bar, headings](int index) {
        bar->setValue(index == 0 ? 0 : headings[index]->y() - 6);
        // Several short groups can share the last viewport. Keep the clicked
        // heading selected, even when the scrollbar has reached its limit.
        settingsSection = index;
    });
    tabs->setObjectName("settingsSections");
    header->addWidget(tabs);
    const auto buttons = tabs->findChildren<QPushButton*>(Qt::FindDirectChildrenOnly);
    for (int i = 0; i < buttons.size(); ++i) {
        buttons[i]->setObjectName("section-" + QString::number(i));
        // At the bottom two sections can be visible together. Match the active
        // heading to the tab even when the scrollbar cannot move any further.
        auto mark = [heading = headings[i]](bool current) {
            heading->setProperty("settingsCurrent", current);
            heading->style()->unpolish(heading);
            heading->style()->polish(heading);
            heading->update();
        };
        connect(buttons[i], &QPushButton::toggled, headings[i], mark);
        mark(buttons[i]->isChecked());
        connect(buttons[i], &QPushButton::clicked, tabs, [button = buttons[i]] { button->setChecked(true); });
    }
    const int offset = settingsOffset, selected = settingsSection;
    connect(bar, &QScrollBar::valueChanged, tabs, [this, headings, buttons, bar, scroll](int value) {
        if (page != Settings || !content->isAncestorOf(scroll))
            return;
        settingsOffset = value;
        int active = 0;
        while (active + 1 < headings.size() && headings[active + 1]->y() <= value + 18)
            ++active;
        if (value > 0 && value == bar->maximum())
            active = int(headings.size()) - 1;
        buttons[active]->setChecked(true);
        settingsSection = active;
    });
    // Restore after Qt has calculated the scroll range, also on a settings
    // refresh caused by changing startup, glass or lightweight mode.
    const QString anchor = settingsAnchor;
    settingsAnchor.clear();
    QTimer::singleShot(0, tabs, [this, bar, scroll, offset, selected, buttons, anchor] {
        if (page != Settings || !content->isAncestorOf(scroll))
            return;
        if (!anchor.isEmpty()) {
            if (auto* target = content->findChild<QWidget*>(anchor)) {
                bar->setValue(target->y() - 6);
                return;
            }
        }
        bar->setValue(offset);
        settingsOffset = bar->value();
        settingsSection = selected;
        buttons[selected]->setChecked(true);
    });
}

void Window::launchTerminal(int shell) {
    if (busy || !terminalEnabled || shell != terminalShell)
        return;
    if (!ready()) {
        notify("请先登录或导入可用节点");
        return;
    }
    if (!terminalProxyReady()) {
        notify(ui::caption("请先建立受保护的连接，再使用终端代理"));
        return;
    }
    auto open = [this, shell] {
        if (!terminalEnabled || !engine.running() || !terminalProxyReady())
            return;
        if (network) {
            notify("终端启动已通过离线检查");
            return;
        }
        auto error = ui::openTerminal(port, shell);
        if (!error.isEmpty())
            notify(error);
    };
    if (!running)
        launch(false, open);
    else
        open();
}

void Window::testLanding() {
    if (!running || busy || policy.at("landingEnabled") != true) {
        notify("请先保存并启用落地代理，然后启动内核");
        return;
    }
    task([this] {
        auto ms = engine.landingDelay();
        return [this, ms] {
            notify(ms > 0 ? QString("落地代理可用，延迟 %1 ms").arg(ms)
                          : "落地代理测试失败，请检查所选入口与出口设置");
        };
    });
}

void Window::savePolicy(Json value, bool landing) {
    if (busy)
        return;
    Json next;
    try {
        auto merged = policy;
        const auto fields = landing ? std::vector{"landingEnabled", "landingIndex", "landings"}
                                  : std::vector{"rulesEnabled", "rules", "services"};
        for (const auto* key : fields)
            merged[key] = value.at(key);
        next = ml::normalizePolicy(merged);
    } catch (const std::runtime_error& e) {
        notify(QString::fromUtf8(e.what()));
        return;
    }
    const auto affected = runtimeChanges(policy) != runtimeChanges(next);
    // Strict mode strips all routing rules until a new, explicitly unprotected
    // session. Saving a rule must not interrupt the protected connection.
    const bool restart = affected && running && (landing || runtime.allowDirectFallback);
    const bool reconnect = restart && connected();
    if (reconnect) {
        const auto started = connectedAt;
        const auto original = policy;
        if (!confirm(this, "重新连接", "使新设置生效需要短暂断开，再按当前方式重新连接。继续应用？"))
            return;
        if (busy || ending || started != connectedAt || original != policy) {
            notify("连接或设置已变更，请重新确认。");
            return;
        }
    }
    auto commit = [this, next, restart, reconnect, landing] {
        if (!save(&next))
            return;
        policy = next;
        if (auto panel = landing ? landingPanel : rulePanel)
            panel->setProperty("unsaved", false);
        auto show = [this] {
            notify(effectiveMode() == "rule" ? "已保存，规则与出口已更新" : "设置已保存，自定义规则仅在规则模式生效");
        };
        if (restart) {
            disconnectCore([this, reconnect, show] {
                launch(
                    reconnect,
                    [this, show] {
                        show();
                        if (autoOn)
                            measure(true);
                    },
                    reconnect);
            }, StopReason::Restart);
        } else {
            render(page);
            notify(!landing && effectiveMode() != "rule" ? "已保存，切换到规则模式后生效"
                       : running ? "设置已保存" : "设置已保存，启动内核时生效");
        }
    };
    if (!restart) {
        commit();
        return;
    }
    // Validate a disposable config before interrupting the current connection.
    task(
        [this, next, commit, reconnect, opts = runtime] {
            engine.start(data.files.yaml, port, mode.toStdString(), reconnect && route == "tun",
                         simple ? Json::object() : data.routing, groupName.toStdString(), true,
                         simple ? std::set<std::string>{} : excludedNames(terms), unifiedDelay, data.nodeDns, next,
                         data.mainGroup, true, opts, reconnect && !opts.allowDirectFallback && !network);
            return commit;
        },
        [this](QString e) { notify("未应用，已保留原有设置。" + e); });
}
