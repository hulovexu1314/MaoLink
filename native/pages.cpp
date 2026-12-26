#include "window.hpp"
#include "service_mode.hpp"
#include "quota.hpp"
#include "connections.hpp"
#include "policy_editor.hpp"
#include "preferences.hpp"
#include "terminal.hpp"
#include "flags.hpp"
using namespace ui;
namespace {
const QStringList modes{"rule", "global", "direct"}, routes{"system", "tun", "local"};
const QStringList routeLabels{"系统代理", "TUN 模式", "仅本地端口"};
const QString localPrefix = QStringLiteral("127.0.0.1:");
QString fmt(qint64 v) {
    double n = double(v);
    int unit = 0;
    while (n >= 1024 && unit < 4) {
        ++unit;
        n /= 1024;
    }
    return QString::number(n, 'f', unit && n < 100 ? 1 : 0) + " " + QStringList{"B", "KB", "MB", "GB", "TB"}[unit];
}
QString date(QString value) {
    bool ok = false;
    auto t = value.toLongLong(&ok);
    if (!ok)
        return value.isEmpty() ? "—" : value;
    if (t <= 0)
        return "—";
    return QDateTime::fromMSecsSinceEpoch(t < 100000000000LL ? t * 1000 : t).toString("yyyy-MM-dd HH:mm");
}
auto card(QVBoxLayout* v, QString role = "card") {
    auto box = surface(role);
    v->addWidget(box);
    return column(box, 11, 16, 12);
}
auto line(QVBoxLayout* v, QString ic, QString title, QString detail, bool fixed = true,
          const QPixmap& image = {}) {
    auto h = row();
    v->addLayout(h);
    h->addWidget(fixed ? titleBlock(ic, title, detail) : dataTitleBlock(ic, title, detail, image), 1);
    return h;
}
void details(QVBoxLayout* container, QList<QPair<QString, QString>> pairs) {
    auto h = row();
    container->addLayout(h);
    for (const auto& [title, value] : pairs) {
        auto v = column(nullptr, 5);
        h->addLayout(v, 1);
        v->addWidget(label(title, "muted"));
        v->addWidget(label(value.isEmpty() ? QString("—") : value, "strong", true));
    }
}
QString protocol(QString name) {
    return name == "DIRECT" ? "直连" : name == "REJECT" ? "拒绝" : "代理组";
}

// Reflow the existing widgets against the scroll viewport. The width already
// accounts for side navigation, scrollbar and the current monitor's scale.
class OverviewLayout final : public QBoxLayout {
    QVBoxLayout* body;
    QWidget* rates;

  public:
    OverviewLayout(QVBoxLayout* parent, QWidget* viewport, QWidget* chart)
        : QBoxLayout(TopToBottom), body(parent), rates(chart) {
        setSpacing(11);
        body->addLayout(this, 3);
        body->addWidget(rates, 1);
        viewport->installEventFilter(this);
    }
    bool eventFilter(QObject*, QEvent* e) override {
        if (e->type() == QEvent::Resize) {
            const auto width = static_cast<QResizeEvent*>(e)->size().width();
            // A scrollbar may appear during reflow. Keep a margin around the breakpoint.
            const bool wide = width >= (direction() == LeftToRight ? 1190 : 1220);
            if (wide != (direction() == LeftToRight)) {
                setDirection(wide ? LeftToRight : TopToBottom);
                setStretch(1, wide ? 1 : 0);
                body->setStretchFactor(this, wide ? 2 : 3);
                body->setStretchFactor(rates, wide ? 3 : 1);
                rates->setMaximumHeight(wide ? 580 : 340);
            }
        }
        return false;
    }
};
} // namespace
QString Window::subscriptionTitle() const {
    if (accountActive())
        return QString::fromStdWString(std::wstring(ml::maomaoyun().name()));
    if (activeSubscription >= 0 && activeSubscription < subscriptions.size())
        return subscriptions.at(activeSubscription).name;
    return ready() ? "本地订阅" : "未选择订阅";
}
void Window::shell() {
    const bool accountPage = page == Service || page == Devices;
    const auto navigation = accountPage ? Profile : page > Settings ? Settings : page;
    auto main = row(content, 0);
    auto side = surface("sidebar");
    main->addWidget(side);
    auto v = column(side, 3, 12, 11);
    v->addSpacing(3);
    auto logo = brand();
    v->addWidget(logo);
    v->addSpacing(5);
    auto workspace = row(nullptr, 0);
    auto heading = label("    工作区", "small");
    workspace->addWidget(heading, 1);
    auto toggle = button("", {}, "text", "PanelLeftClose", "sidebarToggle");
    toggle->setFixedSize(32, 30);
    toggle->setIconSize({20, 20});
    workspace->addWidget(toggle, 0, Qt::AlignCenter);
    v->addLayout(workspace);
    v->addSpacing(2);
    QList<QPushButton*> links;
    struct Nav {
        Page key;
        QString title, ic, id;
    };
    QString title;
    for (const auto& item : QList<Nav>{{Home, "连接概览", "LayoutDashboard", "home"},
                                       {Nodes, "节点选择", "Network", "nodes"},
                                       {Profile, "订阅管理", "Cloud", "profile"},
                                       {Logs, "运行日志", "ScrollText", "logs"},
                                       {Settings, "设置管理", "Settings", "settings"}}) {
        if (page == item.key)
            title = item.title;
        auto link = button("", [this, item] { navigate(item.key); },
                           item.key == navigation ? "current" : "nav", item.ic, "nav-" + item.id);
        link->setProperty("sidebarTip", item.title);
        links.append(link);
        v->addWidget(link);
    }
    v->addStretch();
    auto footer = new QWidget;
    auto bottom = column(footer, 9);
    bottom->addWidget(rule());
    auto foot = row(nullptr, 3);
    foot->addWidget(label("MaoLink " + QCoreApplication::applicationVersion(), "small"));
    foot->addStretch();
    foot->addWidget(label("第三方客户端", "small"));
    bottom->addLayout(foot);
    v->addWidget(footer);
    // Resize in place. Rebuilding the page here would discard edits and restart data loads.
    const auto layoutSidebar = [this, side, logo, heading, footer, toggle, links] {
        side->setFixedWidth(sidebarWidth());
        logo->findChild<QLabel*>("brandName")->setVisible(!sidebarCollapsed);
        logo->layout()->setContentsMargins(sidebarCollapsed ? 6 : 0, 0, 0, 0);
        heading->setVisible(!sidebarCollapsed);
        footer->setVisible(!sidebarCollapsed);
        const QString iconName = sidebarCollapsed ? "PanelLeftOpen" : "PanelLeftClose";
        toggle->setProperty("themeIcon", iconName);
        toggle->setIcon(icon(iconName, "#6555ed", 20));
        toggle->setProperty("sidebarTip", sidebarCollapsed ? "展开侧栏" : "收起侧栏");
        auto controls = links;
        controls.append(toggle);
        for (auto* control : controls) {
            const auto tip = control->property("sidebarTip").toString();
            control->setToolTip(ui::caption(tip));
            control->setAccessibleName(ui::caption(tip));
            if (control == toggle)
                continue;
            control->setStyleSheet(sidebarCollapsed ? "text-align:center;padding:0;" : "");
            control->setText(sidebarCollapsed ? QString{} : "   " + tip);
            bindCaption(control);
        }
    };
    layoutSidebar();
    connect(toggle, &QPushButton::clicked, side, [this, layoutSidebar] {
        const auto columns = nodeColumns(width());
        sidebarCollapsed = !sidebarCollapsed;
        layoutSidebar();
        if (page == Nodes && gridArea && nodeColumns(width()) != columns)
            drawGrid();
        if (!network) {
            QSettings prefs(local::dataDir() + "/appearance.ini", QSettings::IniFormat);
            prefs.setValue("sidebarCollapsed", sidebarCollapsed);
        }
    });
    auto canvas = new QWidget;
    canvas->setObjectName("canvas");
    canvas->setAttribute(Qt::WA_StyledBackground);
    auto scroll = scrolling(canvas);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    auto body = column(canvas, 11);
    body->setContentsMargins(20, 36, 20, 18);
    auto head = row();
    QVBoxLayout* settingsHeader = nullptr;
    if (page == Settings) {
        auto right = column(nullptr, 0);
        main->addLayout(right, 1);
        auto top = new QWidget;
        top->setObjectName("settingsHeader");
        top->setAttribute(Qt::WA_StyledBackground);
        settingsHeader = column(top, 11);
        settingsHeader->setContentsMargins(20, 36, 20, 8);
        settingsHeader->addLayout(head);
        right->addWidget(top);
        right->addWidget(scroll, 1);
        body->setContentsMargins(20, 6, 20, 18);
    } else {
        main->addWidget(scroll, 1);
        body->addLayout(head);
    }
    if (page > Settings) {
        if (accountPage)
            head->addWidget(button(
                "返回订阅", [this] { navigate(Profile); }, "text", "ArrowLeft", "backSubscriptions"));
        else
            head->addWidget(button("返回设置", [this] { navigate(Settings); }, "text", "ArrowLeft", "backSettings"));
        title = settingsTitle(page);
    }
    head->addWidget(label(title, "h2"));
    head->addStretch();
    if (page == Home) {
        if (homeModules & HomeFlows)
            head->addWidget(button("实时连接", [this] { navigate(Connections); }, "text", "Activity", "homeFlows"));
        if (homeModules & HomeTools)
            head->addWidget(button("网络诊断与测试", [this] { navigate(NetworkTools); }, "text", "Globe2", "homeNetwork"));
        auto* edit = button("", [this] { customizeHome(); }, "text", "SlidersHorizontal", "editHome");
        edit->setFixedWidth(36);
        edit->setToolTip("自定义概览");
        edit->setAccessibleName(edit->toolTip());
        head->addWidget(edit);
    }
    if (page != Profile)
        head->addWidget(label(running ? "●  内核已就绪" : "●  内核已停止", running ? "ok" : "chip"));
    if (page != Profile && running && !connected())
        head->addWidget(button("停止内核", [this] { disconnectCore(); }, "text", "Square", "stopCore"));
    if (page == Settings && connected())
        head->addWidget(button("断开连接", [this] { disconnectCore(); }, "text", "Square", "disconnectSettings"));
    if (page != Settings)
        body->addSpacing(1);
    if ((page == Home || page == Nodes) && !information.isEmpty())
        body->addWidget(label(information, "warning", true));
    if ((page == Home || page == Nodes) && (simple || !routingError.isEmpty()))
        routingControls(body);
    if (page == Home && ready() && effectiveMode() == "rule" && !policy.at("services").empty()) {
        QStringList selectors;
        for (const auto& group : groups)
            selectors << QString::fromStdString(group.name);
        if (selectors.isEmpty() && !groupName.isEmpty())
            selectors << groupName;
        const auto missing = ui::unavailableServices(policy.at("services"), selectors, endpoints);
        if (!missing.isEmpty()) {
            auto* warning = row();
            warning->addWidget(label(missing.join("、") + "的出口已失效，将拒绝匹配的请求。", "warning", true), 1);
            warning->addWidget(button("重新选择出口", [this] { navigate(CustomRules); }, "text", "Waypoints"));
            body->addLayout(warning);
        }
    }
    switch (page) {
    case Home:
        home(body, scroll->viewport());
        break;
    case Nodes:
        nodes(body);
        break;
    case Connections:
        body->addWidget(ui::connections(engine, &workers, [this, session = connectedAt](Json entry) {
            if (busy || ending || page != Connections)
                return;
            auto next = policy;
            auto& rules = next.at("rules");
            for (const auto& rule : rules)
                if (rule.at("type") == entry.at("type") &&
                    (rule.at("value") == entry.at("value") ||
                     (entry.at("type") == "PROCESS-NAME" &&
                      QString::fromStdString(rule.at("value").get<std::string>()).compare(
                          QString::fromStdString(entry.at("value").get<std::string>()), Qt::CaseInsensitive) == 0))) {
                    notify("该匹配条件已有规则，请在设置管理中编辑。");
                    return;
                }
            auto prompt = QString("在自定义规则首位添加 %1 · %2 → %3？")
                              .arg(QString::fromStdString(entry.at("type").get<std::string>()),
                                   QString::fromStdString(entry.at("value").get<std::string>()),
                                   QString::fromStdString(entry.at("target").get<std::string>()));
            if (!next.value("rulesEnabled", false) && !rules.empty())
                prompt += "\n将同时打开自定义规则开关，已有的启用项也将生效。";
            if (effectiveMode() != "rule")
                prompt += "\n当前路由模式保持不变，切换到规则模式后生效。";
            if (!confirm(this, "确认创建规则", prompt) || busy || ending || page != Connections || next != policy)
                return;
            if (session != connectedAt || !running) {
                notify("连接状态已变更，请重新选择连接。");
                return;
            }
            rules.insert(rules.begin(), entry);
            next["rulesEnabled"] = true;
            savePolicy(std::move(next), false);
        }), 1);
        break;
    case Profile:
        profile(body);
        break;
    case Devices:
    case Service:
        // render() checks the active provider's capabilities before opening these pages.
        body->addWidget(makeServices(canvas, serviceCall(), page == Devices ? "deviceList" : "notice"));
        break;
    case Logs:
        logPage(body);
        break;
    case Settings:
        settings(body, settingsHeader, scroll);
        break;
    default:
        break;
    }
    if (page == Logs || page == Connections)
        body->setStretch(body->count() - 1, 1);
    else
        body->addStretch(page == Home ? 0 : 1);
}
void Window::customizeHome() {
    auto* editor = new QDialog(this);
    if (network)
        editor->setAttribute(Qt::WA_DontShowOnScreen);
    editor->setAttribute(Qt::WA_DeleteOnClose);
    editor->setWindowTitle("自定义概览");
    editor->setMinimumWidth(340);
    auto* layout = column(editor, 12, 20, 18);
    layout->addWidget(label("显示在连接概览中", "h3"));
    layout->addWidget(label("连接按钮和当前节点始终保留。", "muted", true));
    QList<QCheckBox*> boxes;
    for (const auto& [key, title] : QList<QPair<int, QString>>{
            {HomeModes, "路由模式与连接方式"}, {HomeStats, "本次用量与速率"}, {HomeChart, "速率曲线"},
            {HomeQuota, "套餐摘要（订阅提供时）"}, {HomeTools, "网络诊断与测试入口"}, {HomeFlows, "实时连接入口"}}) {
        auto* box = new QCheckBox(title, editor);
        box->setObjectName("homeOption" + QString::number(key));
        box->setProperty("module", key);
        box->setChecked(homeModules & key);
        layout->addWidget(box);
        boxes << box;
    }
    boxes.at(2)->setEnabled(boxes.at(1)->isChecked());
    connect(boxes.at(1), &QCheckBox::toggled, boxes.at(2), [chart = boxes.at(2)](bool enabled) {
        if (!enabled)
            chart->setChecked(false);
        chart->setEnabled(enabled);
    });
    auto* footer = row();
    layout->addLayout(footer);
    footer->addWidget(button("恢复默认", [boxes] {
        for (auto* box : boxes)
            box->setChecked(DefaultHome & box->property("module").toInt());
    }, "text", "", "homeReset"));
    footer->addStretch();
    footer->addWidget(button("取消", [editor] { editor->reject(); }));
    footer->addWidget(button("保存", [editor] { editor->accept(); }, "primary", "", "homeSave"));
    connect(editor, &QDialog::accepted, this, [this, boxes] {
        int mask = 0;
        for (auto* box : boxes)
            if (box->isChecked())
                mask |= box->property("module").toInt();
        if (!(mask & HomeStats))
            mask &= ~HomeChart;
        if (!network) {
            QSettings prefs(local::dataDir() + "/appearance.ini", QSettings::IniFormat);
            prefs.setValue("homeModules", mask);
            prefs.sync();
            if (prefs.status() != QSettings::NoError) {
                notify("概览设置未能保存");
                return;
            }
        }
        homeModules = mask;
        if (page == Home)
            render(Home);
    });
    editor->open();
}
void Window::home(QVBoxLayout* body, QWidget* viewport) {
    auto statCard = surface();
    statCard->setObjectName("homeStatistics");
    statCard->setHidden(!(homeModules & HomeStats));
    statCard->setMaximumHeight(340);
    auto overview = new OverviewLayout(body, viewport, statCard);
    auto hero = new Hero(connected());
    hero->setMinimumHeight(152);
    hero->setMaximumHeight(360);
    auto h = row(hero, 12, 28, 12);
    auto status = column(nullptr, 0);
    h->addLayout(status, 1);
    auto message = connected() ? (route == "local" ? "本地代理已启用" : "已连接")
                               : guardConfirmed ? "网络保护中" : guardPending ? "保护状态待核对" : ready() ? "未连接" : "等待同步配置";
    status->addStretch();
    auto state = row(nullptr, 11);
    auto indicator = surface(connected() ? "online" : "offline");
    indicator->setFixedSize(16, 16);
    state->addWidget(indicator);
    auto headline = label(message, "live");
    headline->setObjectName("connectionState");
    state->addWidget(headline);
    if (route != "local" && connected())
        state->addWidget(label(ui::caption(routeLabels.value(routes.indexOf(route))), "chip"));
    state->addStretch();
    status->addLayout(state);
    if (ready() && !connected() && !guardPending && !runtime.allowDirectFallback &&
        (network || !ml::serviceMode::enabled())) {
        status->addSpacing(4);
        auto* hint = label("点击连接可选免安装的用户模式或服务保护", "muted", true);
        hint->setObjectName("connectionHint");
        status->addWidget(hint);
        status->addSpacing(6);
    } else
        status->addSpacing(16);
    auto info = row(nullptr, 25);
    auto metric = [&](QString title, QString glyph, QLabel* value) {
        auto group = column(nullptr, 3);
        auto heading = row(nullptr, 6);
        auto pic = label("");
        setGlyph(pic, glyph, 16, "#68738e");
        heading->addWidget(pic);
        heading->addWidget(label(ui::caption(title), "muted"));
        heading->addStretch();
        group->addLayout(heading);
        auto number = row(nullptr, 5);
        number->addWidget(value);
        group->addLayout(number);
        info->addLayout(group);
        return number;
    };
    timeView = label("00:00:00", "time");
    metric("连接时长", "Clock3", timeView);
    if (terminalEnabled) {
        auto divider = surface("rule");
        divider->setFixedSize(1, 40);
        info->addWidget(divider);
        auto localPort = label(localPrefix + QString::number(port), "strong");
        localPort->setObjectName("overviewPort");
        localPort->setToolTip(localPrefix + QString::number(port));
        auto address = metric("本地代理地址", "Monitor", localPort);
        auto copy = button("", [this] {
            QApplication::clipboard()->setText(localPrefix + QString::number(port));
            notify("已复制本机代理地址");
        }, "text", "Copy", "overviewCopy");
        copy->setFixedSize(28, 28);
        copy->setToolTip(ui::caption("复制地址") + " · " + localPort->toolTip());
        copy->setAccessibleName(copy->toolTip());
        address->addWidget(copy);
        address->addStretch();
    }
    info->addStretch(1);
    status->addLayout(info);
    status->addStretch();
    auto dial = column(nullptr, 12);
    dial->addStretch();
    h->addLayout(dial);
    h->addSpacing(28);
    auto power = button(
        "",
        [this] {
            if (connected())
                disconnectCore();
            else if (!ready() && !accountActive())
                navigate(Profile);
            else if (!ready())
                sync();
            else
                launch(true);
        },
        "power", ready() ? "Power" : "RefreshCw", "power");
    power->setFixedSize(80, 80);
    dial->addWidget(power, 0, Qt::AlignCenter);
    auto action = connected() ? "断开连接" : ready() ? "点击连接" : accountActive() ? "同步配置" : "选择订阅";
    power->setAccessibleName(ui::caption(action));
    dial->addWidget(label(ui::caption(action), "strong"), 0, Qt::AlignCenter);
    dial->addStretch();
    overview->addWidget(hero, 1);
    auto controlsPanel = new QWidget;
    controlsPanel->setMaximumHeight(360);
    auto controls = column(controlsPanel, 11);
    overview->addWidget(controlsPanel);
    if (!data.issue.empty())
        controls->addWidget(label(QString::fromStdWString(data.issue), "warning", true));
    const auto* test = urlTest(groupName);
    if (!test)
        test = urlTest(selected());
    const bool automatic = test && test->fixed.empty();
    const auto shown = connected() && !liveNode.isEmpty() ? liveNode : selected();
    auto current =
        line(card(controls), autoOn || automatic ? "Sparkles" : "Globe2", nodeDisplayName(shown),
             ready() ? (autoOn      ? "智能优选 · "
                        : automatic ? "订阅自动选择 · "
                                    : "手动选择 · ") +
                           groupName + (policy.at("landingEnabled") == true ? "   ·   落地代理" : "") +
                           (effectiveMode() == "rule" && policy.at("rulesEnabled") == true ? "   ·   自定义规则" : "")
                     : "同步配置后可选择节点",
             false, types.contains(shown) ? nodeFlag(shown) : QPixmap{});
    if (connected() && effectiveMode() != "direct" && types.contains(shown)) {
        overviewDelay = label("测速中", "chip");
        overviewDelay->setObjectName("overviewDelay");
        overviewDelay->setToolTip("当前节点 HTTPS 延迟，每 30 秒复测");
        current->addWidget(overviewDelay);
    }
    if (ready() || accountActive()) {
        const auto source = ui::caption("当前订阅：%1").arg(subscriptionTitle());
        auto badge = label(fontMetrics().elidedText(source, Qt::ElideRight, 184), "chip");
        badge->setObjectName("overviewSubscription");
        badge->setToolTip(source.toHtmlEscaped());
        current->addWidget(badge);
    }
    current->addWidget(button(
        ready() ? "切换节点" : "选择订阅", [this] { render(ready() ? Nodes : Profile); }, "subtle",
        "ChevronRight"));
    if (homeModules & HomeQuota) {
        QString usage;
        bool warning = false;
        if (accountActive() && (!data.quotaTotal.empty() || !data.quotaUsed.empty() || !data.expire.empty())) {
            const auto summary = quotaSummary(data);
            usage = QString("剩余 %1   ·   已用 %2   ·   到期 %3").arg(summary.left, summary.used,
                           date(QString::fromStdWString(data.expire)));
            warning = summary.usedPercent.value_or(0) >= 90;
        } else if (!accountActive() && activeSubscription >= 0 && activeSubscription < subscriptions.size()) {
            usage = subscriptions.at(activeSubscription).usageSummary();
            warning = subscriptions.at(activeSubscription).usageWarning();
        }
        if (!usage.isEmpty()) {
            auto* plan = label(usage, warning ? "warning" : "muted", true);
            plan->setObjectName("homeQuota");
            plan->setTextFormat(Qt::PlainText);
            controls->addWidget(plan);
        }
    }
    auto options = card(controls);
    options->parentWidget()->setHidden(!(homeModules & HomeModes));
    controls->setStretchFactor(current->parentWidget(), 1);
    controls->setStretch(controls->count() - 1, 2);
    int m = int(modes.indexOf(effectiveMode())), r = int(routes.indexOf(route));
    auto item = line(options, "Waypoints", "路由模式",
                     !runtime.allowDirectFallback ? QString("严格保护使用全局代理，允许直连回退后可切换") :
                     QStringList{simple ? "单组转发，使用所选节点" : "按照配置中的分流规则转发",
                                 "所有流量使用所选代理组", "所有流量直接连接"}
                         .value(m));
    auto modeBox = segments({"规则", "全局", "直连"}, m, [this](int i) { selectMode(modes[i]); });
    modeBox->setObjectName("mode");
    modeBox->setEnabled(runtime.allowDirectFallback);
    modeBox->setFixedWidth(280);
    item->setAlignment(item->itemAt(0)->widget(), Qt::AlignVCenter);
    item->addWidget(modeBox, 0, Qt::AlignVCenter);
    options->addWidget(rule());
    auto path = line(options, "Cable", "连接方式",
                     connected() ? "断开后可切换连接方式"
                                 : QStringList{"点击连接后接管 Windows 系统代理",
                                               "虚拟网卡需服务模式或管理员权限",
                                               "仅提供 HTTP 和 SOCKS5 端口"}
                                       .value(r));
    auto routeBox = segments(routeLabels, r, [this](int i) {
        if (!connected()) {
            route = routes[i];
            save();
            render(Home);
        }
    });
    routeBox->setObjectName("route");
    routeBox->setFixedWidth(modeBox->width());
    routeBox->setEnabled(!connected());
    if (connected())
        routeBox->setToolTip("已连接，断开后可更换连接方式");
    path->setAlignment(path->itemAt(0)->widget(), Qt::AlignVCenter);
    path->addWidget(routeBox, 0, Qt::AlignVCenter);
    auto statsLine = row(statCard, 21, 19, 10);
    auto rates = new QGridLayout;
    rates->setContentsMargins(0, 0, 0, 0);
    rates->setHorizontalSpacing(9);
    rates->setVerticalSpacing(0);
    auto stat = [&](int index, QString name) {
        auto arrow = label(index ? "↑" : "↓", index ? "uploadMark" : "downloadMark");
        rates->addWidget(arrow, index, 0);
        rates->addWidget(label(ui::caption(name), "muted"), index, 1);
        auto value = label("", "rate");
        value->setMinimumWidth(104);
        rates->addWidget(value, index, 2, Qt::AlignRight | Qt::AlignVCenter);
        return value;
    };
    downView = stat(0, "下载");
    upView = stat(1, "上传");
    statsLine->addLayout(rates);
    graph = new Chart;
    graph->setHidden(!(homeModules & HomeChart));
    graph->setMinimumHeight(64);
    statsLine->addWidget(graph, 1);
    if (!(homeModules & HomeChart))
        statsLine->addStretch();
    auto separator = surface("rule");
    separator->setFixedSize(1, 52);
    statsLine->addWidget(separator);
    auto usage = column(nullptr, 5);
    usage->addStretch();
    usage->addWidget(label(ui::caption("本次用量"), "muted"));
    totalView = label("", "rate");
    totalView->setMinimumWidth(97);
    usage->addWidget(totalView);
    usage->addStretch();
    statsLine->addLayout(usage);
    metrics();
}
void Window::metrics() {
    if (!timeView)
        return;
    if (overviewDelay && page == Home) {
        const auto name = liveNode.isEmpty() ? selected() : liveNode;
        overviewDelay->setText(measuredNode != name || !measuredMs ? "测速中"
                               : measuredMs > 0 ? QString::number(measuredMs) + " ms" : "超时");
    }
    const auto secs =
        connected() ? std::max(qint64(0), (QDateTime::currentMSecsSinceEpoch() - connectedAt) / 1000) : 0;
    auto two = [](qint64 v) { return QString::number(v).rightJustified(2, '0'); };
    timeView->setText(two(secs / 3600) + ":" + two(secs / 60 % 60) + ":" + two(secs % 60));
    upView->setText(fmt(stats.up) + "/s");
    downView->setText(fmt(stats.down) + "/s");
    totalView->setText(fmt(stats.upTotal + stats.downTotal));
    if ((homeModules & (HomeStats | HomeChart)) == (HomeStats | HomeChart)) {
        graph->values = history;
        graph->update();
    }
}
void Window::nodes(QVBoxLayout* body) {
    pollLink(true);
    if (ready() && (!healthUpdated.isValid() || healthUpdated.elapsed() > 900000))
        refreshHealth();
    auto panel = card(body, "smart");
    const auto* test = urlTest(groupName);
    if (test) {
        const bool pinned = !test->fixed.empty();
        auto controls =
            line(panel, "Waypoints", "订阅自动选择",
                 pinned ? "已手动固定节点，恢复后由内核自动切换。" : "内核按订阅间隔测速，使用下方排除清单。");
        controls->addWidget(label(pinned ? "手动固定" : "自动选择", pinned ? "chip" : "ok"));
        if (pinned)
            controls->addWidget(
                button("恢复自动选择", [this] { resumeUrlTest(); }, "primary", "RefreshCw", "resumeUrlTest"));
    } else if (hasAutoGroup()) {
        line(panel, "Waypoints", "订阅自动选择", "在下方选择自动组，由内核按订阅规则测速选线。");
    } else {
        auto controls = line(panel, "Sparkles", "智能优选", "每 5 分钟复测，兼顾近 7 天稳定性与本轮延迟。");
        auto level = new QComboBox;
        level->setObjectName("smartLevel");
        level->setAccessibleName("优选灵敏度");
        level->addItems({"稳健", "均衡", "灵敏"});
        level->setCurrentIndex(smartLevel);
        level->setToolTip("稳健更看重稳定性，适合会议。均衡兼顾延迟，灵敏更快跟随当前测速。");
        connect(level, &QComboBox::activated, level, [this, level](int index) {
            const int old = smartLevel;
            smartLevel = index;
            if (!save()) {
                smartLevel = old;
                level->setCurrentIndex(old);
            } else if (autoOn && running && !remaining) {
                reconfirm = false;
                measure(true);
            }
        });
        controls->addWidget(level);
        auto run = button(
            autoOn ? "重新优选" : "开启优选", [this] { setAuto(true, keys->text(), true); },
            autoOn ? "subtle" : "primary", autoOn ? "RefreshCw" : "Zap", "smart");
        run->setEnabled(ready() && !candidates({}).isEmpty());
        controls->addWidget(run);
        if (autoOn)
            controls->addWidget(button("关闭优选", [this] { setAuto(false, keys->text(), false); }, "text"));
    }
    auto edit = row(nullptr, 10);
    panel->addLayout(edit);
    edit->addWidget(label("排除关键词"));
    keys = input("输入地区或节点名称，用逗号、分号分隔", {}, terms.join("，"));
    keys->setObjectName("keywords");
    edit->addWidget(keys, 1);
    edit->addWidget(button(
        "香港",
        [this] {
            auto s = keys->text().trimmed();
            if (!s.split(QRegularExpression("[,，;；、]")).contains("香港"))
                keys->setText(s.isEmpty() ? "香港" : s + "，香港");
        },
        "subtle", "Plus"));
    edit->addWidget(
        button("保存关键词", [this] { setAuto(autoOn, keys->text(), autoOn); }, "subtle", {}, "saveKeys"));
    panel->addWidget(label("排除词仅用于自动选线。右键节点可查看近 7 天健康度、对比 HTTP 和 HTTPS 延迟。",
                           "muted", true));
    panel->addWidget(rule());
    auto status = row();
    panel->addLayout(status);
    autoLabel = label(remaining                ? "正在测速…"
                      : !autoInfo.isEmpty()    ? autoInfo
                      : autoOn                 ? "智能优选已开启"
                      : unifiedDelay           ? "统一延迟 · HTTPS 复测"
                                               : "完整耗时 · HTTPS 首次请求",
                      "muted", true);
    status->addWidget(autoLabel, 1);
    auto count = candidates(terms).size();
    status->addWidget(
        label(test ? QString("自动组成员  %1").arg(displayed().size())
                   : QString("候选  %1     |     匹配排除词  %2").arg(count).arg(candidates({}).size() - count),
              "muted"));
    auto toolbar = row();
    body->addLayout(toolbar);
    auto search = input("搜索节点", "Search", filter);
    search->setObjectName("search");
    toolbar->addWidget(search, 1);
    connect(search, &QLineEdit::textChanged, search, [this](QString s) {
        filter = s;
        drawGrid();
    });
    auto selector = new QComboBox;
    selector->setObjectName("group");
    selector->setFixedWidth(158);
    toolbar->addWidget(selector);
    for (const auto& g : groups)
        selector->addItem(QString::fromStdString(g.name));
    if (groups.empty())
        selector->addItem(ready() ? groupName : "仅供预览");
    selector->setCurrentText(groupName);
    selector->setEnabled(groups.size() > 1);
    connect(selector, &QComboBox::textActivated, selector, [this](QString target) {
        if (groupName == target)
            return;
        cancelMeasure();
        if (!running) {
            for (const auto& g : groups) {
                if (g.name != target.toStdString())
                    continue;
                groupName = target;
                choice = QString::fromStdString(g.now);
                if (selectionExpired)
                    information.clear();
                selectionExpired = false;
                explicitChoice = g.type == "Selector" || !g.fixed.empty();
                autoOn = false;
                autoInfo.clear();
                filter.clear();
                save();
                render(Nodes);
                break;
            }
            return;
        }
        task(
            [this, target] {
                engine.setGroup(target.toStdString());
                auto latest = engine.selected();
                auto state = engine.groups();
                return [this, target, latest, state = std::move(state)] {
                    groups = state;
                    groupName = target;
                    choice = QString::fromStdString(latest);
                    const auto* test = urlTest(groupName);
                    explicitChoice = !test || !test->fixed.empty();
                    autoOn = false;
                    autoInfo.clear();
                    filter.clear();
                    save();
                    render(Nodes);
                };
            },
            [this](QString e) {
                if (autoOn)
                    repeat.start(1000);
                render(Nodes);
                notify(e);
            });
    });
    auto ordering = new QComboBox;
    ordering->setObjectName("sort");
    ordering->setAccessibleName("节点排序");
    ordering->addItems({"原始顺序", "延迟优先", "稳定优先"});
    ordering->setCurrentIndex(sort);
    connect(ordering, &QComboBox::activated, ordering, [this](int index) {
        sort = index;
        reorderGrid();
    });
    toolbar->addWidget(ordering);
    pingButton = button(
        remaining ? QString("剩余 %1").arg(remaining) : "全部测速", [this] { measure(false); }, "primary",
        "Activity", "ping");
    toolbar->addWidget(pingButton);
    pingButton->setEnabled(ready() && !remaining && !candidates({}).isEmpty());
    pingButton->setToolTip(QString("通过节点访问 gstatic，%1，%2 路并发，显示内核原值（毫秒）")
                               .arg(unifiedDelay         ? "优先计第二次 HTTPS 请求"
                                                           : "包括建连及 TLS 握手")
                               .arg(probeLimit));
    if (!ready())
        body->addWidget(label(QString::fromStdWString(data.issue), "warning", true));
    gridArea = new QWidget;
    body->addWidget(gridArea);
    drawGrid();
}
int Window::stability(const QString& node) const {
    const auto it = healthNodes.find(node.toStdString());
    return it == healthNodes.end() ? -1 : it->value("score", -1);
}
void Window::showHealth(const QString& node) {
    auto it = healthNodes.find(node.toStdString());
    QString text = "暂无记录，请先测速。每个节点 30 秒内只记录一次，满 3 次后显示评分。";
    if (it != healthNodes.end()) {
        auto get = [&](const char* field) { return it->at(field).get<int>(); };
        auto ms = [](int n) { return QString::number(n) + " ms"; };
        QStringList trend;
        for (const auto& value : it->at("trend")) {
            const auto n = value.get<int>();
            trend << (n < 0 ? QStringLiteral("—") : n == 0 ? QStringLiteral("超时") : QString::number(n));
        }
        text = QString("健康度  %1     可用率  %2%（%3 / %4）\n"
                       "中位延迟  %5     波动  %6     飙升率  %7\n\n"
                       "每 24 小时中位延迟（从早到晚，毫秒）\n%8\n"
                       "最近采样  %9\n\n波动为 P90 与中位数之差。健康度按可用率扣除波动和飙升影响。")
            .arg(get("score") < 0 ? "满 3 次后评分" : QString::number(get("score")) + " 分")
            .arg(get("uptime")).arg(get("ok")).arg(get("count"))
            .arg(get("ok") ? ms(get("median")) : "—", get("ok") ? ms(get("spread")) : "—",
                 get("ok") ? QString::number(get("spikes")) + "%" : "—", trend.join("  ·  "),
                 QDateTime::fromSecsSinceEpoch(it->at("last").get<qint64>()).toString("MM-dd HH:mm"));
    }
    QMessageBox dialog(this);
    dialog.setWindowTitle("近 7 天健康度");
    dialog.setTextFormat(Qt::PlainText);
    dialog.setText(node);
    dialog.setInformativeText(text + "\n\n仅保存在本机，按网络、订阅和测速方式区分。");
    auto clear = dialog.addButton("清空全部历史", QMessageBox::DestructiveRole);
    dialog.addButton("关闭", QMessageBox::RejectRole);
    dialog.exec();
    if (dialog.clickedButton() == clear && confirm(this, "清空测速历史", "清空本机所有网络和订阅的测速记录？")) {
        healthCache = Json::object();
        healthNodes.clear();
        healthBlocked = false;
        persistHealth();
        drawGrid();
    }
}
void Window::updateDelayLabel(const QString& node) {
    auto* value = delayLabels.value(node).data();
    if (!value)
        return;
    const auto ms = delays.value(node);
    value->setText(ms > 0 ? QString::number(ms) + " ms" : ms < 0 ? "超时" : "…");
    const QString role = ms > 0 ? "latency" : "muted";
    if (value->property("role").toString() != role) {
        value->setProperty("role", role);
        value->style()->unpolish(value);
        value->style()->polish(value);
    }
}
QStringList Window::gridNodes() const {
    auto list = displayed().filter(filter, Qt::CaseInsensitive);
    if (sort) {
        QHash<QString, int> order;
        order.reserve(list.size());
        for (const auto& node : list) {
            const auto value = delays.value(node);
            if (sort == 2) {
                const auto it = healthNodes.find(node.toStdString());
                const int score = stability(node);
                const int typical = score >= 0 ? it->value("median", 0) : 0;
                order.insert(node, score < 0 ? INT_MAX : (100 - score) * 65536 + (typical ? typical : 65535));
            } else {
                order.insert(node, value > 0 ? value : INT_MAX);
            }
        }
        std::stable_sort(list.begin(), list.end(),
                         [&](const auto& a, const auto& b) { return order.value(a) < order.value(b); });
    }
    return list;
}
void Window::reorderGrid() {
    sortRefresh.stop();
    if (!gridArea)
        return;
    auto* grid = qobject_cast<QGridLayout*>(gridArea->layout());
    const auto list = gridNodes();
    if (list.isEmpty())
        return;
    if (!grid || grid->count() != list.size() || delayLabels.size() != list.size()) {
        drawGrid();
        return;
    }
    // Reuse the existing layout items, including focus and the menu connections.
    bool moved = false;
    QHash<QString, QLayoutItem*> items;
    for (int i = 0; i < grid->count(); ++i) {
        auto* item = grid->itemAt(i);
        const auto key = item->widget()->accessibleName();
        moved |= key != list.at(i);
        items.insert(key, item);
    }
    if (!moved)
        return;
    if (items.size() != list.size() ||
        std::any_of(list.cbegin(), list.cend(), [&](const auto& n) { return !items.contains(n); })) {
        drawGrid();
        return;
    }
    while (grid->count())
        grid->takeAt(grid->count() - 1);
    const int columns = nodeColumns(width());
    for (int i = 0; i < list.size(); ++i)
        grid->addItem(items.value(list.at(i)), i / columns, i % columns);
}
void Window::drawGrid() {
    if (!gridArea)
        return;
    sortRefresh.stop();
    delayLabels.clear();
    auto old = gridArea->layout();
    if (old) {
        while (auto item = old->takeAt(0)) {
            if (auto w = item->widget()) {
                w->hide();
                w->deleteLater();
            }
            delete item;
        }
        delete old;
    }
    auto grid = new QGridLayout(gridArea);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setSpacing(10);
    const auto list = gridNodes();
    const int columns = nodeColumns(width());
    for (int i = 0; i < columns; ++i)
        grid->setColumnStretch(i, 1);
    if (list.isEmpty()) {
        grid->addWidget(
            label(ready() ? "没有符合搜索条件的节点" : "暂无节点，请在「订阅」中同步或导入。", "muted", true),
            0, 0, 1, columns);
        return;
    }
    int pos = 0;
    const auto current = selected();
    for (auto& node : list) {
        auto chosen = ready() && node == current;
        auto box = button("", [this, node] { selectNode(node); }, chosen ? "selected" : "node", {}, "node");
        box->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        box->setFixedHeight(68);
        box->setToolTip(node.toHtmlEscaped());
        box->setAccessibleName(node);
        if (types.contains(node)) {
            box->setContextMenuPolicy(Qt::CustomContextMenu);
            connect(box, &QWidget::customContextMenuRequested, box, [this, box, node](QPoint pos) {
                auto menu = new QMenu(box);
                menu->setAttribute(Qt::WA_DeleteOnClose);
                menu->addAction("近 7 天健康度", this, [this, node] { showHealth(node); });
                auto compare = menu->addAction(ui::caption("对比 HTTP / HTTPS 延迟"), this,
                                               [this, node] { compareDelay(node); });
                compare->setEnabled(!remaining && !busy);
                menu->popup(box->mapToGlobal(pos));
            });
        }
        box->setEnabled(ready());
        auto h = row(box, 7, 11, 9);
        if (types.contains(node) || !ready()) {
            auto flag = ui::nodeFlag(node);
            if (!flag.isNull()) {
                auto pic = label("");
                pic->setObjectName("nodeFlag");
                ui::setFlag(pic, flag);
                pic->setFixedSize(24, 18);
                h->addWidget(pic, 0, Qt::AlignVCenter);
            }
        }
        auto v = column(nullptr, 4);
        h->addLayout(v, 1);
        auto name = label(types.contains(node) || !ready() ? ui::nodeDisplayName(node) : node, "strong");
        name->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        if (chosen)
            name->setProperty("role", "selectedName");
        v->addWidget(name);
        auto detail = ready() ? types.value(node, protocol(node)) : QString("仅预览");
        if (urlTest(node))
            detail = "订阅自动组";
        if (const auto score = stability(node); score >= 0)
            detail += QString("  ·  健康 %1").arg(score);
        if (types.contains(node) && local::excluded(terms, node))
            detail += "   自动时排除";
        auto subtitle = label(detail, "muted");
        subtitle->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        v->addWidget(subtitle);
        int ms = delays.value(node);
        auto lat = label(ms > 0 ? QString::number(ms) + " ms" : ms < 0 ? "超时" : "", "muted");
        delayLabels.insert(node, lat);
        if (ms > 0)
            lat->setProperty("role", "latency");
        if (ms == 0)
            setGlyph(lat, chosen ? "CircleCheck" : "Signal", 18, chosen ? "#6555ed" : "#435073");
        h->addWidget(lat);
        for (auto l : box->findChildren<QLabel*>())
            l->setAttribute(Qt::WA_TransparentForMouseEvents);
        grid->addWidget(box, pos / columns, pos % columns);
        ++pos;
    }
}

void Window::pasteSubscription() {
    if (busy || ending || (page != Profile && page != Import))
        return;
    const auto value = QApplication::clipboard()->text();
    if (value.trimmed().isEmpty()) {
        notify(ui::caption("剪贴板中没有可粘贴的文本。"));
        return;
    }
    if (page == Profile)
        render(Import);
    if (auto text = content->findChild<QPlainTextEdit*>("subtext")) {
        text->insertPlainText(value);
        text->setFocus();
    }
}
void Window::importer(QVBoxLayout* form) {
    form->addWidget(label(
        ui::caption(connected() ? "新订阅只会保存到列表，不影响当前连接。订阅地址和节点配置可能包含凭据，请勿分享。"
                                : "导入后会选中这份订阅。订阅地址和节点配置可能包含凭据，请勿分享。"),
        "tip", true));
    auto name = input("订阅名称（可选）");
    name->setObjectName("subscriptionName");
    name->setAccessibleName(ui::caption("订阅名称"));
    name->setMaxLength(64);
    form->addWidget(name);
    auto heading = row();
    heading->addWidget(label("订阅链接或配置文本"), 1);
    heading->addWidget(button("粘贴", [this] { pasteSubscription(); }, "text", "Clipboard", "pasteSubscription"));
    form->addLayout(heading);
    auto text = new QPlainTextEdit;
    text->setObjectName("subtext");
    text->setAccessibleName(ui::caption("订阅链接或配置文本"));
    text->setFixedHeight(108);
    text->setPlaceholderText(ui::caption("粘贴 HTTPS 订阅地址、节点链接、Mihomo / Clash YAML 或 sing-box JSON"));
    form->addWidget(text);
    text->setFocus();
    auto h = row();
    form->addLayout(h);
    h->addWidget(button(
        "选择配置文件", [this, name] { chooseSubscriptionFile(name->text()); }, "text", "FileUp", "importFile"));
    h->addStretch();
    h->addWidget(button(
        connected() ? "保存订阅" : "导入订阅",
        [this, text, name] { importData(text->toPlainText(), {}, name->text()); }, "primary", "ArrowDownToLine",
        "import"));
    form->addWidget(
        label(ui::caption("也可选择本地文件，支持 YAML、YML、sing-box JSON、TXT 和 CONF。"), "muted", true));
}
void Window::routingControls(QVBoxLayout* panel) {
    if (!ready() || data.routing.empty())
        return;
    const bool failed = !routingError.isEmpty();
    const auto effect = "原直连和拦截规则暂停，规则模式下进入代理的流量都走所选节点。";
    auto controls = row();
    panel->addLayout(controls);
    if (simple || failed) {
        auto message = simple ? QString("已启用单组兼容模式，当前未使用订阅分组和规则。\n") + effect
                              : routingError + "\n切换为单组后，" + effect;
        auto status = label(message, failed ? "warning" : "tip", true);
        status->setObjectName("routingStatus");
        status->setTextInteractionFlags(Qt::TextSelectableByMouse);
        controls->addWidget(status, 1);
    } else {
        controls->addWidget(titleBlock("Waypoints", "使用订阅中的分组与规则", QString("切换为单组后，") + effect),
                            1);
    }
    auto toggle = button(
        simple ? "恢复订阅规则" : "切换为单组", [this] { toggleRouting(); }, failed ? "primary" : "subtle",
        "Waypoints", "toggleRouting");
    toggle->setEnabled(!connected());
    if (connected())
        toggle->setToolTip("请先断开连接");
    controls->addWidget(toggle);
}
QWidget* Window::accountPlan() {
    auto box = surface("card");
    box->setObjectName("accountPlan");
    auto plan = column(box, 8, 14, 12);
    const auto host = QUrl(base).host();
    const auto identity = host.isEmpty() ? email : email + "   ·   " + host;
    auto heading = line(plan, "WalletCards", data.plan.empty() ? "我的套餐" : QString::fromStdWString(data.plan),
                        fontMetrics().elidedText(identity, Qt::ElideMiddle, 300), false);
    heading->itemAt(0)->widget()->setToolTip(identity.toHtmlEscaped());
    if (accountActive())
        heading->addWidget(button("刷新用量", [this] { refreshUsage(true); }, "text", "RefreshCw", "refreshUsage"));
    plan->addWidget(quota(data));
    if (accountActive() && usageRefreshPaused()) {
        auto* paused = label("网络保护尚未解除，自动刷新已暂停。用量来自上次更新。", "muted", true);
        paused->setObjectName("usageRefreshPaused");
        plan->addWidget(paused);
    }
    QString reset = date(QString::fromStdWString(data.resetAt));
    bool ok = false;
    const auto days = QString::fromStdWString(data.resetDays).toInt(&ok);
    if (reset == "—" && ok && days >= 0 && days <= 36500 && data.usageAt > 0)
        reset = "预计 " + QDateTime::fromMSecsSinceEpoch(data.usageAt).date().addDays(days).toString("yyyy-MM-dd");
    auto stamp = [](qint64 time) {
        return time > 0 ? QDateTime::fromMSecsSinceEpoch(time).toString("yyyy-MM-dd HH:mm:ss") : QString("—");
    };
    auto dates = row(nullptr, 12);
    plan->addLayout(dates);
    auto field = [&](const QString& first, const QString& second) {
        dates->addWidget(label(first + "\n" + second, "muted", true), 1);
    };
    field("到期时间    " + date(QString::fromStdWString(data.expire)), "下次重置    " + reset);
    field("用量更新    " + stamp(data.usageAt),
          "节点更新    " + stamp(accountActive() ? updated : cachedAccount.updated));
    return box;
}

void Window::subscriptionDetails(QVBoxLayout* body) {
    const bool account = accountActive();
    if (!information.isEmpty())
        body->addWidget(label(information, "warning", true));

    auto overview = card(body);
    overview->parentWidget()->setObjectName("subscriptionOverview");
    auto node = selected();
    auto connection = line(overview, "Network", ready() ? nodeDisplayName(node) : "等待同步配置",
                           ready() ? groupName : "暂时没有可连接的节点", false,
                           types.contains(node) ? nodeFlag(node) : QPixmap{});
    if (ready() || data.preview)
        connection->addWidget(button(
            ready() ? "查看节点" : "查看预览", [this] { render(Nodes); }, "subtle", "ChevronRight",
            "subscriptionNodes"));
    if (!data.issue.empty())
        overview->addWidget(label(QString::fromStdWString(data.issue), "warning", true));
    overview->addWidget(rule());
    details(overview,
            {{"当前订阅", fontMetrics().elidedText(subscriptionTitle(), Qt::ElideRight, 165)},
             {"当前组节点", QString::number(displayed().size()) + " 个"},
             {"最近更新", updated > 0 ? QDateTime::fromMSecsSinceEpoch(updated).toString("yyyy-MM-dd HH:mm:ss")
                                      : QString("—")}});
    if (!account && !subscription.isEmpty()) {
        auto sub = line(overview, "Link2", QUrl(subscription).host() + "/••••••••", "仅复制到本机剪贴板", false);
        sub->addWidget(button(
            "复制订阅地址",
            [this] {
                QApplication::clipboard()->setText(subscription);
                notify("已复制，请勿分享给他人");
            },
            "text", "Copy", "copySubscriptionUrl"));
    }
    if (account && data.profileGen > 0)
        overview->addWidget(label("服务端配置生成时间    " + (data.profileGen >= 100000000000LL
                                                                  ? QDateTime::fromMSecsSinceEpoch(data.profileGen)
                                                                  : QDateTime::fromSecsSinceEpoch(data.profileGen))
                                                                 .toString("yyyy-MM-dd HH:mm:ss"),
                                  "muted"));
    if (runtime.dnsOverride && !runtime.nodeServers.isEmpty())
        overview->addWidget(label("节点域名解析    使用本机指定的节点 DNS", "muted"));
    else if (account && !data.nodeDns.empty())
        overview->addWidget(label("节点域名解析    使用账号配置指定的加密 DNS", "muted"));
    auto diag = card(body);
    diag->parentWidget()->setObjectName("subscriptionDiagnostics");
    auto top = row();
    diag->addLayout(top);
    top->addWidget(label("配置诊断", "h3"));
    top->addStretch();
    auto format = new QComboBox;
    format->setObjectName("exportFormat");
    format->setAccessibleName(ui::caption("导出格式"));
    for (auto [name, idx] : QList<QPair<QString, int>>{
             {"Mihomo YAML", 0}, {"sing-box JSON", 3}, {"节点链接 TXT", 1}, {"Base64 订阅 TXT", 2}}) {
        if ((idx == 3 && data.files.singbox.empty()) || (idx == 1 && data.files.links.empty()) ||
            (idx == 2 && data.files.base64.empty()))
            continue;
        format->addItem(name, idx);
    }
    auto exportBtn = button(
        "导出配置", [this, format] { exportFile(format->currentData().toInt()); }, "primary", "ArrowDownToLine",
        "export");
    format->setEnabled(ready());
    exportBtn->setEnabled(ready());
    top->addWidget(format);
    top->addWidget(exportBtn);
    routingControls(diag);
    auto band = surface("band");
    diag->addWidget(band);
    auto rowInfo = row(band, 12, 14, 10);
    auto source = label(subscriptionTitle(), "selectedName");
    source->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    source->setToolTip(source->text().toHtmlEscaped());
    rowInfo->addWidget(source, 1);
    rowInfo->addWidget(label("→    " + coreName() + " x64", "strong"));
    rowInfo->addStretch();
    rowInfo->addWidget(label(ready() ? running ? "内核独立运行" : "标准配置已就绪" : "缺少标准参数",
                             ready() ? "ok" : "chip"));
    details(diag, {{"可转换节点", QString::number(data.files.count)},
                   {"跳过", QString::number(data.skipped)},
                   {"预览节点", QString::number(data.preview)},
                   {"实际加载", running ? QString::number(types.size()) : "—"}});
    QMap<QString, int> totals;
    for (const auto& t : std::as_const(types))
        ++totals[t];
    QStringList summary;
    for (auto it = totals.cbegin(); it != totals.cend(); ++it)
        summary << it.key() + " " + QString::number(it.value());
    if (!summary.isEmpty())
        diag->addWidget(label("节点协议     " + summary.join("     "), "muted", true));
    diag->addWidget(label(account && !data.nodeDns.empty()
                              ? "导出文件含节点凭据，不含账号专用 DNS，部分节点可能无法在其他客户端连接。"
                          : ready() ? "只显示可完整转换的格式。导出文件含节点凭据，请妥善保管。"
                                    : "导出需要完整的标准节点，请重新同步或手动导入。",
                          "muted", true));
}
void Window::selectMode(const QString& value) {
    if (busy || ending || value == effectiveMode() || !modes.contains(value))
        return;
    if (!runtime.allowDirectFallback && value != "global") {
        notify("严格防泄漏使用全局代理。允许直连回退后才可使用直连或分流模式");
        if (page == Home)
            render(Home);
        return;
    }
    auto apply = [this, value] {
        mode = value;
        save();
        if (page == Home || page == Settings)
            render(page);
    };
    if (!running)
        apply();
    else
        task(
            [this, value, apply] {
                engine.setMode(value.toStdString());
                return apply;
            },
            [this](QString error) {
                if (!engine.running()) {
                    information = error;
                    log(error, Level::Error);
                    disconnectCore([this, error] {
                        render(page);
                        notify(error);
                    }, StopReason::Failure);
                    return;
                }
                if (page == Home || page == Settings)
                    render(page);
                notify(error);
            });
}
void Window::initTheme() {
    themeTimer.setSingleShot(true);
    themeTimer.setTimerType(Qt::PreciseTimer);
    connect(&themeTimer, &QTimer::timeout, this, [this] { refreshTheme(); });
    connect(
        QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this,
        [this] {
            if (appearance == "auto" && !themeSchedule.timed)
                refreshTheme();
        },
        Qt::QueuedConnection);
    refreshTheme();
}

void Window::refreshTheme(QTime now) {
    const bool automatic = appearance == "auto";
    const bool dark = automatic ? themeSchedule.darkAt(now) : appearance == "dark";
    if (dark != darkMode())
        applyTheme(dark ? "dark" : "light");
    // Resample local wall time at the next minute boundary. The system mode
    // also polls as a fallback when Windows does not deliver a settings event.
    if (automatic && !network)
        themeTimer.start(themeSchedule.timed ? 60000 - now.second() * 1000 - now.msec() : 15000);
    else
        themeTimer.stop();
}

void Window::saveTheme() {
    refreshTheme();
    if (network)
        return;
    try {
        QSettings prefs(local::dataDir() + "/appearance.ini", QSettings::IniFormat);
        prefs.setValue("theme", appearance);
        themeSchedule.write(prefs);
        prefs.sync();
        if (prefs.status() == QSettings::NoError)
            return;
    } catch (...) {
    }
    notify("主题已切换，但无法保存到本机");
}

void Window::pickAppearance(const QString& name) {
    if (name != appearance) {
        appearance = name;
        saveTheme();
    }
}

void Window::appearanceOptions(QVBoxLayout* body) {
    auto first = card(body);
    auto themeRow = line(first, "Monitor", "主题模式", {});
    auto automatic = new QWidget;
    const QStringList themes{"light", "dark", "auto"};
    auto theme =
        segments({"白天", "黑夜", "自动"}, int(themes.indexOf(appearance)), [this, themes, automatic](int i) {
            pickAppearance(themes[i]);
            automatic->setVisible(appearance == "auto");
        });
    theme->setObjectName("theme");
    theme->setFixedWidth(238);
    themeRow->addWidget(theme);
    first->addWidget(automatic);
    auto autoPanel = column(automatic, 11);
    autoPanel->addWidget(rule());
    auto timing = line(autoPanel, "Clock3", "自动切换", {});
    auto times = new QWidget;
    timing->addWidget(times);
    auto fields = row(times, 7);
    auto timeField = [this, fields](QString title, QString id, bool day) {
        auto labelText = label(title, "muted");
        bindCaption(labelText);
        fields->addWidget(labelText);
        auto edit = new QTimeEdit(day ? themeSchedule.day : themeSchedule.night);
        edit->setObjectName(id);
        edit->setAccessibleName(ui::caption(title));
        edit->setDisplayFormat("HH:mm");
        edit->setKeyboardTracking(false);
        edit->setButtonSymbols(QAbstractSpinBox::NoButtons);
        edit->setAlignment(Qt::AlignCenter);
        edit->setFixedWidth(74);
        fields->addWidget(edit);
        connect(edit, &QTimeEdit::timeChanged, edit, [this, edit, day](QTime value) {
            auto& current = day ? themeSchedule.day : themeSchedule.night;
            if (value == (day ? themeSchedule.night : themeSchedule.day)) {
                QSignalBlocker block(edit);
                edit->setTime(current);
                notify("白天和黑夜的开始时间不能相同");
                return;
            }
            current = value;
            saveTheme();
        });
    };
    timeField("白天", "dayStart", true);
    fields->addSpacing(4);
    timeField("黑夜", "nightStart", false);
    auto source = new QComboBox;
    source->setObjectName("themeSource");
    source->setAccessibleName(ui::caption("自动切换"));
    source->setFixedWidth(178);
    source->addItems({ui::caption("跟随系统"), ui::caption("按时间切换")});
    source->setCurrentIndex(themeSchedule.timed ? 1 : 0);
    timing->addWidget(source);
    connect(source, &QComboBox::currentIndexChanged, automatic, [this, times](int index) {
        themeSchedule.timed = index == 1;
        times->setVisible(themeSchedule.timed);
        saveTheme();
    });
    times->setVisible(themeSchedule.timed);
    automatic->setVisible(appearance == "auto");
    first->addWidget(rule());
    auto glassRow = line(first, "Sparkles", "液态玻璃", "白天和黑夜均使用半透明面板与柔光边缘");
    glassRow->addWidget(optionSwitch("液态玻璃", "glass", glass, [this](bool on) {
        glass = on;
        updateGlass();
        if (!network) {
            try {
                QSettings prefs(local::dataDir() + "/appearance.ini", QSettings::IniFormat);
                prefs.setValue("glass", glass);
                prefs.sync();
                if (prefs.status() != QSettings::NoError)
                    notify("外观未能保存，仅本次生效");
            } catch (...) {
                notify("外观未能保存，仅本次生效");
            }
        }
        render(Settings);
    }));
    first->addWidget(rule());
    first->addWidget(preferenceControls());
}

void Window::behaviorOptions(QVBoxLayout* body) {
    startOnLogin(card(body));
    auto behaviorCard = card(body);
    auto behavior = line(behaviorCard, "Layers3", "关闭方式", "点击右上角关闭按钮时执行");
    const QStringList actions{"minimize", "tray", "quit"};
    auto closeSelector =
        segments({"最小化", "到托盘", "退出程序"}, int(actions.indexOf(closeBehavior)), [this, actions](int i) {
            closeBehavior = actions[i];
            save();
            if (!tray && i == 1)
                notify("系统托盘不可用时将最小化到任务栏");
        });
    closeSelector->setObjectName("closeBehavior");
    closeSelector->setFixedWidth(246);
    behavior->addWidget(closeSelector);
    behaviorCard->addWidget(rule());
    auto light = line(behaviorCard, "Layers3", "轻量模式", "自动开启后，隐藏到托盘 30 秒即释放页面");
    auto on = button(
        autoLight ? "自动已开启" : "自动已关闭",
        [this] {
            autoLight = !autoLight;
            save();
            render(Settings);
        },
        autoLight ? "primary" : "subtle", {}, "autoLight");
    on->setEnabled(tray != nullptr);
    light->addWidget(on);
    auto enter = button("立即进入", [this] { toggleLight(); }, "subtle", {}, "lightMode");
    enter->setEnabled(tray != nullptr);
    light->addWidget(enter);
}

void Window::applicationOptions(QVBoxLayout* body) {
    auto panel = card(body);
    auto dir = line(panel, "FolderOpen", "本机数据", "%LOCALAPPDATA%\\MaoLink，会话受当前 Windows 用户保护");
    dir->addWidget(button(
        "打开文件夹", [] { QDesktopServices::openUrl(QUrl::fromLocalFile(local::dataDir())); }, "subtle",
        "ExternalLink"));

    auto foot = row();
    body->addLayout(foot);
    foot->addStretch();
    foot->addWidget(button("退出程序", [this] { leave(); }, "text", "Power", "quit"));
}

void Window::proxySettings(QVBoxLayout* body) {
    auto panel = card(body);
    auto listener =
        line(panel, "Router", "本地代理入口", connected() ? "本机应用连接此地址，断开后可修改端口" : "本机应用使用此地址接入 HTTP 或 SOCKS5 代理");
    auto spin = new QSpinBox;
    spin->setButtonSymbols(QAbstractSpinBox::NoButtons);
    spin->setLocale(QLocale::c());
    spin->setRange(1024, 65535);
    spin->setPrefix(localPrefix);
    spin->setValue(portDraft.value_or(port));
    spin->setFixedWidth(164);
    spin->setObjectName("port");
    spin->setAccessibleName("本地代理端口");
    spin->setToolTip(connected() ? "断开连接后可修改端口" : "端口范围 1024 – 65535");
    spin->setReadOnly(connected());
    listener->addWidget(spin);
    auto setPort = button(
        "保存",
        [this, spin] {
            if (connected() || busy || !spin->hasAcceptableInput() || spin->value() == port)
                return;
            const auto previous = port;
            port = spin->value();
            if (!save()) {
                port = previous;
                return;
            }
            portDraft.reset();
            if (running)
                disconnectCore([this] { launch(false); }, StopReason::Restart);
            else {
                render(page);
                notify("端口已保存");
            }
        },
        "primary", {}, "savePort");
    setPort->setEnabled(false);
    listener->addWidget(setPort);
    auto copy = button(
        "复制地址",
        [this] {
            QApplication::clipboard()->setText(localPrefix + QString::number(port));
            notify("已复制本机代理地址");
        },
        "subtle", "Copy", "copyEndpoint");
    listener->addWidget(copy);
    panel->addWidget(rule());
    auto terminal = terminalControls(
        port, terminalEnabled, terminalShell, [this] { return terminalProxyReady(); },
        [this](bool state, int shell) {
            terminalEnabled = state;
            terminalShell = shell;
            save();
        },
        [this](int shell) { launchTerminal(shell); }, [this](QString text) { notify(text); });
    panel->addWidget(terminal);
    auto measures = card(body);
    auto delayRow = line(measures, "Timer", "节点测速",
                         connected()          ? "断开连接后可修改测速方式"
                                                : "统一延迟优先计第二次请求，完整耗时含建连和握手");
    auto method = segments({"统一延迟", "完整耗时"}, unifiedDelay ? 0 : 1, [this](int i) {
        if (connected() || busy || unifiedDelay == (i == 0))
            return;
        unifiedDelay = (i == 0);
        healthNodes.clear();
        healthUpdated.invalidate();
        delays.clear();
        autoInfo.clear();
        save();
        if (running)
            disconnectCore([this] { launch(false); }, StopReason::Restart);
    });
    method->setObjectName("delayMode");
    method->setEnabled(!connected());
    method->setFixedWidth(238);
    delayRow->addWidget(method);
    measures->addWidget(rule());
    auto limitRow = line(measures, "Gauge", "批量测速并发", "下轮测速生效，网络拥挤时可切换至逐个测速");
    auto limit = segments({"逐个", "3 路", "5 路"}, (probeLimit - 1) / 2, [this](int i) {
        probeLimit = 1 + i * 2;
        save();
    });
    limit->setObjectName("probeLimit");
    limit->setFixedWidth(238);
    limitRow->addWidget(limit);

    // Commands and copy always refer to the saved listener, never an uncommitted port.
    auto update = [this, spin, setPort, copy, terminal, method] {
        const bool saved = spin->text() == localPrefix + QString::number(port);
        if (saved)
            portDraft.reset();
        else
            portDraft = spin->value();
        setPort->setEnabled(!saved && !connected() && spin->hasAcceptableInput());
        copy->setEnabled(saved);
        copy->setToolTip(saved ? localPrefix + QString::number(port) : "请先保存端口");
        terminal->setEnabled(saved);
        method->setEnabled(!connected() && (saved || !running));
    };
    connect(spin, &QSpinBox::valueChanged, spin, update);
    connect(spin, &QSpinBox::editingFinished, spin, update);
    connect(spin->findChild<QLineEdit*>(), &QLineEdit::textChanged, spin, update);
    update();
}
