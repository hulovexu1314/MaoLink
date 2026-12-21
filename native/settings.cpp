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
    if (p.at("rulesEnabled") == true)
        for (auto& r : p.at("rules"))
            if (r.at("enabled") == true)
                j["rules"].push_back(r);
    if (p.at("landingEnabled") == true)
        j["landing"] = p.at("landings").at(p.at("landingIndex").get<size_t>());
    return j;
}
} // namespace

bool Window::discardEdits() {
    return !policyPanel || !policyPanel->property("unsaved").toBool() ||
           confirm(this, "尚未保存", "放弃当前页面的修改并离开？");
}
void Window::navigate(Page next) {
    if (!busy && !ending && next != page && discardEdits())
        render(next);
}
QString Window::settingsTitle(Page key) {
    switch (key) {
    case NetworkTools:
        return "网站测试与 IP";
    case Advanced:
        return "内核与网络";
    case ProxyConfig:
        return "代理配置";
    case CustomRules:
        return "自定义规则";
    case Landing:
        return "落地代理";
    case Traffic:
        return "本机流量统计";
    case Service:
        return "服务中心";
    case Devices:
        return "我的设备";
    case Logs:
        return "运行日志";
    case About:
        return "关于 MaoLink";
    default:
        return {};
    }
}
void Window::settingsDetail(QVBoxLayout* body) {
    if (page == NetworkTools) {
        body->addWidget(ui::networkTools(port, running, bool(network)), 1);
        return;
    }
    if (page == Advanced) {
        advanced(body);
        return;
    }
    if (page == Traffic) {
        body->addWidget(traffic.page(), 1);
        return;
    }
    if (page == ProxyConfig) {
        proxySettings(body);
        return;
    }
    if (page == Landing || page == CustomRules) {
        if (!routingError.isEmpty())
            body->addWidget(label(routingError, "warning", true));
        if (page == CustomRules && mode != "rule")
            body->addWidget(
                label("当前路由模式不会匹配自定义规则。可在连接概览切换到「规则」模式。", "warning", true));
        if (page == Landing)
            body->addWidget(
                label("开启后，主代理组和全局代理经所选节点转到 SOCKS5 出口。订阅中的直连、拒绝和其他组保持原样。",
                      "tip", true));
        else if (policy.at("landingEnabled") == true)
            body->addWidget(label("「代理」走所选入口节点，「落地代理」再经已选的 SOCKS5 出口。", "tip", true));
        if (!policyPanel) {
            auto apply = [this](Json v) { savePolicy(std::move(v)); };
            policyPanel = page == CustomRules ? ruleEditor(policy, apply)
                                              : landingEditor(
                                                    policy, apply, [this] { testLanding(); },
                                                    running && policy.at("landingEnabled") == true);
        }
        body->addWidget(policyPanel, 1);
        return;
    }
    if (page == About) {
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
        body->addWidget(settingsItem("开源许可", "查看随客户端提供的第三方许可", "BookOpen", "licenses", [this] {
            auto path = ml::package::root() + "/licenses";
            if (!QDir(path).exists() || !QDesktopServices::openUrl(QUrl::fromLocalFile(path)))
                notify("请在完整发行包的 licenses 目录查看开源许可");
        }));
        return;
    }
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
    section("外观与语言");
    appearanceOptions(body);
    section("启动与关闭");
    behaviorOptions(body);

    auto tiles = [body] {
        auto grid = new QGridLayout;
        grid->setSpacing(10);
        grid->setColumnStretch(0, 1);
        grid->setColumnStretch(1, 1);
        body->addLayout(grid);
        return grid;
    };
    section("代理与分流");
    auto grid = tiles();
    auto tile = [&](Page destination, QString hint, QString glyph, QString id, int span = 1) {
        const auto pos = grid->count();
        grid->addWidget(settingsItem(settingsTitle(destination), hint, glyph, "settings-" + id,
                                     [this, destination] { navigate(destination); }),
                        pos / 2, pos % 2, 1, span);
    };
    tile(ProxyConfig, "本地端口、终端代理与测速", "Router", "proxy");
    tile(Advanced, "内核、运行模式、DNS 与 IPv6", "Cpu", "advanced");
    auto& list = policy.at("landings");
    auto landing = policy.at("landingEnabled") == true;
    tile(Landing,
         landing ? QString("已开启  ·  第 %1 个出口").arg(policy.at("landingIndex").get<int>() + 1)
                 : QString("未开启  ·  已保存 %1 个").arg(list.size()),
         "Waypoints", "landing");
    int active = 0;
    for (auto& rule : policy.at("rules"))
        if (rule.at("enabled") == true)
            ++active;
    tile(CustomRules,
         policy.at("rulesEnabled") == true ? QString("已开启  ·  启用 %1 条").arg(active)
                                           : QString("未开启  ·  已保存 %1 条").arg(policy.at("rules").size()),
         "ListFilter", "rules");
    section("流量与诊断");
    grid = tiles();
    tile(Traffic, "今天、近 7 天和近 30 天", "ChartNoAxesCombined", "traffic");
    tile(NetworkTools, "站点连通性与公网 IP 查询", "Globe2", "network");
    tile(Logs, "分级查看与导出诊断日志", "ScrollText", "logs", 2);
    section("应用");
    grid = tiles();
    tile(About, "版本与开源许可", "CircleHelp", "about", 2);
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
    QTimer::singleShot(0, tabs, [this, bar, scroll, offset, selected, buttons] {
        if (page != Settings || !content->isAncestorOf(scroll))
            return;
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
    auto open = [this, shell] {
        if (!terminalEnabled || !engine.running())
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

void Window::savePolicy(Json value) {
    if (busy)
        return;
    Json next;
    try {
        next = ml::normalizePolicy(value);
    } catch (const std::runtime_error& e) {
        notify(QString::fromUtf8(e.what()));
        return;
    }
    const auto affected = runtimeChanges(policy) != runtimeChanges(next);
    const bool restart = affected && running;
    const bool reconnect = restart && connected();
    if (reconnect && !confirm(this, "重新连接", "使新设置生效需要短暂断开，再按当前方式重新连接。继续应用？"))
        return;
    auto commit = [this, next, restart, reconnect] {
        if (!network) {
            try {
                auto j = profileState();
                j["localPolicy"] = next;
                local::write(profilePath(), j);
            } catch (...) {
                notify("保存失败，原有规则与代理设置未改变");
                return;
            }
        }
        policy = next;
        if (policyPanel)
            policyPanel->setProperty("unsaved", false);
        auto show = [this] {
            notify(mode == "rule" ? "已保存，规则与出口已更新" : "设置已保存，自定义规则仅在规则模式生效");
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
            });
        } else {
            render(page);
            notify(running ? "设置已保存" : "设置已保存，启动内核时生效");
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
                         data.mainGroup, true, opts);
            return commit;
        },
        [this](QString e) { notify("未应用，已保留原有设置。" + e); });
}
