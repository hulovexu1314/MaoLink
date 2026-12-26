#include "window.hpp"
#include "service_mode.hpp"
#include "terminal.hpp"
#include "preferences.hpp"
#include "flags.hpp"
#include <windows.h>
using namespace ui;

namespace {
QString speed(qint64 n) {
    return n < 1048576 ? QString::number(n / 1024.0, 'f', 1) + " KB/s"
                       : QString::number(n / 1048576.0, 'f', 1) + " MB/s";
}
QString plain(QString name) {
    return name.replace('&', "&&").replace('\t', ' ').replace('\n', ' ');
}

QRect trayArea() {
    auto screen = QGuiApplication::screenAt(QCursor::pos());
    if (!screen)
        screen = QGuiApplication::primaryScreen();
    return screen ? screen->availableGeometry() : QRect(0, 0, 800, 600);
}

int pageCapacity() {
    return qBound(6, (trayArea().height() - 72) / 35, 18);
}

// Retain QMenu's native Qt action geometry, accessibility, focus and submenu
// tracking. Only its surface is painted here, including every nested menu.
class TraySurface final : public QObject {
  public:
    explicit TraySurface(QMenu* menu, int width) : QObject(menu) {
        menu->setWindowFlag(Qt::FramelessWindowHint);
        menu->setAttribute(Qt::WA_TranslucentBackground);
        menu->setMinimumWidth(width);
        menu->installEventFilter(this);
        auto density = [menu] {
            const int pad = qBound(1, ((trayArea().height() - 76) / 16 - menu->fontMetrics().height()) / 2, 7);
            const auto css = QString("QMenu {background:transparent;border:none;padding:8px;}"
                                     "QMenu::item {padding:%1px 9px;}"
                                     "QMenu::separator {height:9px;}")
                                 .arg(pad);
            if (menu->styleSheet() != css)
                menu->setStyleSheet(css);
        };
        density();
        connect(menu, &QMenu::aboutToShow, menu, density);
    }

  private:
    bool eventFilter(QObject* obj, QEvent* event) override {
        if (event->type() != QEvent::Paint)
            return false;
        auto menu = static_cast<QMenu*>(obj);
        const bool dark = ui::darkMode();
        const QColor text(dark ? "#eff1fb" : "#212841"), muted(dark ? "#aab4cf" : "#63708c");
        const auto accent = ui::accentTone(QColor(dark ? "#b9adff" : "#5947df"));
        const QColor strong(dark ? "#59e6b8" : "#008869");
        const QColor danger(dark ? "#ffa2ad" : "#c63a51");
        const auto tint = [](QColor c, int alpha) {
            c.setAlpha(alpha);
            return c;
        };
        QPainter p(menu);
        p.setRenderHint(QPainter::Antialiasing);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.setCompositionMode(QPainter::CompositionMode_Source);
        p.fillRect(menu->rect(), Qt::transparent);
        p.setCompositionMode(QPainter::CompositionMode_SourceOver);
        const QRectF shell = QRectF(menu->rect()).adjusted(.5, .5, -.5, -.5);
        QLinearGradient bg(shell.topLeft(), shell.bottomRight());
        bg.setColorAt(0, dark ? QColor("#272a40") : QColor("#ffffff"));
        bg.setColorAt(1, dark ? QColor("#181c2b") : QColor("#f6f8ff"));
        p.setPen(QPen(dark ? QColor("#545976") : QColor("#bfc7de"), 1));
        p.setBrush(bg);
        p.drawRoundedRect(shell, 16, 16);
        auto font = menu->font();
        auto write = [&](QRect rect, QString value, QColor color, int size, bool bold = false,
                         Qt::Alignment align = Qt::AlignLeft) {
            font.setPixelSize(size);
            font.setWeight(bold ? QFont::DemiBold : QFont::Normal);
            p.setFont(font);
            p.setPen(color);
            p.drawText(rect, align | Qt::AlignVCenter,
                       p.fontMetrics().elidedText(value, Qt::ElideRight, rect.width()));
        };
        auto round = [&](QRect rect, QColor color, int radius = 8) {
            p.setPen(Qt::NoPen);
            p.setBrush(color);
            p.drawRoundedRect(rect, radius, radius);
        };
        // The popup can be on a different monitor than the main window.
        // Center non-square flags and align each raster to a physical pixel.
        const auto dpr = menu->devicePixelRatioF();
        auto drawIcon = [&](const QIcon& icon, const QRect& area) {
            const auto image = icon.pixmap(area.size(), dpr);
            const auto size = image.deviceIndependentSize();
            const auto origin = QRectF(area).center() - QPointF(size.width(), size.height()) / 2;
            p.drawPixmap(QPointF((origin * dpr).toPoint()) / dpr, image);
        };
        auto items = menu->actions();
        for (auto a : items) {
            if (!a->isVisible())
                continue;
            auto r = menu->actionGeometry(a);
            if (!r.isValid())
                continue;
            const int x = r.left(), end = r.right(), y = r.center().y();
            const auto id = a->objectName();
            if (a->isSeparator()) {
                p.fillRect(x + 10, y, r.width() - 20, 1, tint(muted, 45));
                continue;
            }
            const bool hot = a == menu->activeAction() && a->isEnabled();
            const bool checked = a->isChecked();
            auto title = a->text().replace("&&", "&");
            if (id == "trayShow") {
                auto area = r.united(menu->actionGeometry(items.at(1)));
                QLinearGradient surface(area.topLeft(), area.bottomRight());
                surface.setColorAt(0, tint(accent, hot ? 58 : 35));
                surface.setColorAt(1, tint(accent, hot ? 31 : 12));
                p.setPen(Qt::NoPen);
                p.setBrush(surface);
                p.drawRoundedRect(area, 11, 11);
                drawIcon(a->icon(), QRect(x + 9, y - 10, 21, 21));
                write(r.adjusted(38, 0, -91, 0), title, text, 14, true);
                const auto state = a->property("online").toBool() ? strong : muted;
                write(r.adjusted(r.width() - 94, 0, -11, 0), a->property("status").toString(), state, 12, true,
                      Qt::AlignRight);
                continue;
            }
            if (id == "trayRates") {
                const int middle = r.center().x();
                write(QRect(x + 6, r.top(), middle - x - 9, r.height()), a->property("down").toString(), strong,
                      13, true, Qt::AlignCenter);
                p.fillRect(middle, y - 6, 1, 13, tint(muted, 65));
                write(QRect(middle + 3, r.top(), end - middle - 9, r.height()), a->property("up").toString(),
                      accent, 13, true, Qt::AlignCenter);
                continue;
            }
            p.save();
            if (!a->isEnabled())
                p.setOpacity(.46);
            const bool quit = id == "trayQuit";
            const QColor ink = quit ? danger : (hot || checked) ? accent : text;
            if (hot || checked)
                round(r.adjusted(0, 1, 0, -1), tint(quit ? danger : accent, hot ? 40 : 23));
            auto image = a->icon();
            if (image.isNull())
                image = ui::icon(a->property("glyph").toString(), hot || checked ? "#6555ed" : "#65728c", 18);
            drawIcon(image, QRect(x + 10, y - 8, 18, 18));
            int right = end - 12;
            if (a->menu()) {
                drawIcon(ui::icon("ChevronRight", hot ? "#6555ed" : "#7b87a3", 15),
                         QRect(end - 24, y - 7, 15, 15));
                right -= 19;
            } else if (id == "trayLight" || id == "trayTerminalToggle") {
                round(QRect(end - 40, y - 8, 30, 17), checked ? accent : tint(muted, 104), 9);
                round(QRect(end - (checked ? 25 : 38), y - 6, 13, 13),
                      checked && dark ? QColor("#222638") : QColor("#ffffff"), 7);
                right -= 38;
            } else if (checked) {
                drawIcon(ui::icon("Check", "#6555ed", 17), QRect(end - 28, y - 8, 17, 17));
                right -= 23;
            }
            const auto detail = a->property("detail").toString();
            const int start = x + 38;
            if (!detail.isEmpty()) {
                int split = qMin(right, start + qMax(82, menu->fontMetrics().horizontalAdvance(title) + 9));
                if (right - split >= 42) {
                    write(QRect(split, r.top(), right - split, r.height()), detail, checked ? accent : muted, 12,
                          false, Qt::AlignRight);
                    right = split - 4;
                }
            }
            write(QRect(start, r.top(), right - start, r.height()), title, ink, 14, checked);
            p.restore();
        }
        return true;
    }
};

QMenu* traySubmenu(QMenu* parent, const QString& text, const QString& glyph, int width = 224) {
    auto sub = new QMenu(text, parent);
    new TraySurface(sub, width);
    sub->menuAction()->setProperty("glyph", glyph);
    parent->addMenu(sub);
    return sub;
}

using AddNode = std::function<void(QMenu*, const QString&)>;
void populateNodes(QMenu* parent, const QStringList& list, int first, int last, int capacity, const AddNode& add) {
    if (last - first <= capacity) {
        for (int i = first; i < last; ++i)
            add(parent, list.at(i));
        return;
    }
    // Bound the number of rows in both the leaf menus and the page picker.
    int step = capacity;
    while ((last - first + step - 1) / step > capacity)
        step *= capacity;
    for (int i = first; i < last; i += step) {
        const int end = qMin(i + step, last);
        auto sub = traySubmenu(parent, QString("%1 – %2").arg(i + 1).arg(end), "Layers3", 292);
        QObject::connect(sub, &QMenu::aboutToShow, sub, [=] {
            if (sub->isEmpty())
                populateNodes(sub, list, i, end, capacity, add);
        });
    }
}
} // namespace
void Window::finishQuietLogin() {
    quietLogin = false;
    guardWarningQueued = false;
    if (loginRetry.isActive()) {
        cancelStartupRecovery();
        log("已取消开机自动重试，请手动连接");
    }
}
void Window::showEvent(QShowEvent* e) {
    finishQuietLogin();
    idleLight.stop();
    if (lightweight) {
        lightweight = false;
        pulse.setInterval(1200);
        render(page);
        content->setEnabled(!busy);
        refreshTray();
    }
    QWidget::showEvent(e);
}
void Window::hideEvent(QHideEvent* e) {
    QWidget::hideEvent(e);
    if (!ending && !lightweight && autoLight && tray)
        idleLight.start();
}
void Window::toggleLight() {
    if (lightweight) {
        activate();
        return;
    }
    if (ending || busy || (!network && !tray) || !discardEdits())
        return;
    lightweight = true;
    idleLight.stop();
    hide();
    // Keep the native top-level window for single-instance activation and release
    // its page, table models, timers and pixmaps. No account or proxy restart.
    render(page);
    QPixmapCache::clear();
    history.clear();
    pulse.setInterval(2500);
    refreshTray();
}
void Window::refreshTray() {
    if (!tray)
        return;
    const auto currentMode = effectiveMode();
    const auto status = connected() ? QString("%1  ·  %2")
                                          .arg(route == "tun"      ? "TUN"
                                               : route == "system" ? "系统代理"
                                                                   : "本地端口",
                                               currentMode == "rule"     ? "规则"
                                               : currentMode == "global" ? "全局"
                                                                         : "直连")
                         : guardPending ? (guardConfirmed ? QString("网络保护仍在生效") : QString("保护状态待核对"))
                         : running      ? QString("本地内核就绪")
                                        : QString("未连接");
    auto text = "MaoLink" + QString(lightweight ? "  ·  轻量模式" : "") + "\n" + status;
    if (running)
        text += "\n" + selected().left(45) + "\n↓ " + speed(stats.down) + "   ↑ " + speed(stats.up);
    if (tray->toolTip() != text)
        tray->setToolTip(text);
}
void Window::trayRoute(QString target) {
    if (busy || !ready())
        return;
    if (connected() && route == target) {
        disconnectCore();
        return;
    }
    auto start = [this, target] {
        if (target == "tun" &&
            !confirm(this, "TUN 模式",
                     ml::serviceMode::enabled() ? "服务将启用虚拟网卡并更改系统路由。继续吗？"
                                                : "启用虚拟网卡并更改系统路由，需要管理员权限。继续吗？"))
            return;
        auto apply = [this, target] {
            route = target;
            save();
            launch(true, {}, true);
        };
        if (connected())
            disconnectCore(apply, StopReason::Restart);
        else
            apply();
    };
    if (connected() && target != "tun" &&
        !confirm(this, "切换连接方式", "断开当前连接后，按新的连接方式重新连接？"))
        return;
    start();
}
void Window::restartCore() {
    if (busy || !ready())
        return;
    const bool online = connected();
    if (online && !confirm(this, "重启内核", "当前连接将中断，重启后会按原方式重新连接。"))
        return;
    if (running)
        disconnectCore([this, online] { launch(online, {}, online); }, StopReason::Restart);
    else
        launch(false);
}
void Window::setupTray(QMenu* menu) {
    idleLight.setInterval(30000);
    idleLight.setSingleShot(true);
    connect(&idleLight, &QTimer::timeout, this, [this] {
        if (isVisible() || !autoLight || lightweight || ending || page <= Reset || hasEdits())
            return;
        if (busy) {
            idleLight.start();
            return;
        }
        toggleLight();
    });
    menu->setObjectName("trayMenu");
    new TraySurface(menu, 282);
    // Qt's Windows tray backend otherwise delegates to TrackPopupMenu, bypassing
    // the widget palette, custom artwork and hit testing of our Qt popup.
    if (tray) {
        // Windows keeps a native copy of the tray icon. Resubmit the set of
        // sizes when Explorer's primary screen or its scale changes.
        auto refreshIcon = [this] { tray->setIcon(windowIcon()); };
        auto watchScreen = [this, refreshIcon](QScreen* screen) {
            connect(screen, &QScreen::logicalDotsPerInchChanged, tray, refreshIcon);
        };
        for (auto* screen : QGuiApplication::screens())
            watchScreen(screen);
        connect(qApp, &QGuiApplication::screenAdded, tray, watchScreen);
        connect(qApp, &QGuiApplication::primaryScreenChanged, tray, refreshIcon);
        connect(tray, &QSystemTrayIcon::activated, menu, [this, menu](auto reason) {
            finishQuietLogin();
            if (reason != QSystemTrayIcon::Context)
                return;
            if (menu->isVisible()) {
                menu->close();
                return;
            }
            const auto pos = QCursor::pos();
            if (auto* screen = QGuiApplication::screenAt(pos); screen && menu->screen() != screen)
                menu->setScreen(screen);
            menu->popup(pos);
            if (QGuiApplication::platformName() == "windows" && menu->isVisible())
                SetForegroundWindow(reinterpret_cast<HWND>(menu->winId()));
        });
    }
    auto go = [this](Page next) {
        activate();
        navigate(next);
    };
    auto add = [this](QMenu* m, QString name, QString id, Done fn) {
        static const QHash<QString, QString> glyphs{{"trayMode-rule", "ListFilter"},
                                                    {"trayMode-global", "Globe2"},
                                                    {"trayMode-direct", "ArrowRight"},
                                                    {"trayProfile", "Cloud"},
                                                    {"trayUpdate", "CloudDownload"},
                                                    {"trayRules", "ListFilter"},
                                                    {"trayLanding", "Waypoints"},
                                                    {"trayRoute-system", "Monitor"},
                                                    {"trayRoute-tun", "ShieldCheck"},
                                                    {"trayRoute-local", "Cable"},
                                                    {"trayDisconnect", "Power"},
                                                    {"trayCloseAll", "WifiOff"},
                                                    {"trayLight", "Sparkles"},
                                                    {"trayTerminalToggle", "Laptop"},
                                                    {"trayCopy", "Copy"},
                                                    {"trayOpenTerminal", "ExternalLink"},
                                                    {"trayTraffic", "ChartNoAxesCombined"},
                                                    {"trayConnections", "Activity"},
                                                    {"trayLogs", "ScrollText"},
                                                    {"traySettings", "Settings"},
                                                    {"trayAdvanced", "ShieldCheck"},
                                                    {"trayNetwork", "Globe2"},
                                                    {"trayAppDir", "FolderOpen"},
                                                    {"trayDataDir", "Database"},
                                                    {"trayRestartCore", "Cpu"},
                                                    {"trayRestartApp", "RefreshCw"},
                                                    {"trayQuit", "LogOut"}};
        auto a = m->addAction(ui::caption(name), this, [this, fn] {
            if (!ending)
                fn();
        });
        a->setObjectName(id);
        a->setProperty("glyph", glyphs.value(id, "CircleDot"));
        a->setProperty("source", name);
        return a;
    };
    auto dashboard = add(menu, "打开 MaoLink", "trayShow", [this] { activate(); });
    dashboard->setIcon(windowIcon());
    auto line = menu->addAction("↓     ↑");
    line->setObjectName("trayRates");
    line->setEnabled(false);
    menu->addSeparator();
    auto modeBox = traySubmenu(menu, "路由模式", "Waypoints");
    auto modeGroup = new QActionGroup(modeBox);
    for (auto [text, value] :
         QList<QPair<QString, QString>>{{"规则", "rule"}, {"全局", "global"}, {"直连", "direct"}}) {
        auto action = add(modeBox, text, "trayMode-" + value, [this, value] {
            if (runtime.allowDirectFallback)
                selectMode(value);
        });
        action->setCheckable(true);
        action->setData(value);
        modeGroup->addAction(action);
    }
    auto nodes = traySubmenu(menu, "节点选择", "Network", 292);
    nodes->setObjectName("trayNodes");
    connect(nodes, &QMenu::aboutToShow, this, [this, nodes, go] {
        for (auto* sub : nodes->findChildren<QMenu*>(QString(), Qt::FindDirectChildrenOnly))
            sub->deleteLater();
        nodes->clear();
        auto open = nodes->addAction(ui::caption("打开节点选择"), this, [go] { go(Nodes); });
        open->setProperty("glyph", "Network");
        if (!ready() || busy)
            return;
        nodes->addSeparator();
        auto list = displayed();
        populateNodes(nodes, list, 0, int(list.size()), pageCapacity(), [this](QMenu* target, const QString& n) {
            auto text = ui::nodeDisplayName(n).simplified();
            const auto ms = delays.value(n);
            auto a = target->addAction(
                plain(target->fontMetrics().elidedText(text, Qt::ElideRight, ms > 0 ? 142 : 196)), this,
                [this, n] {
                    if (!busy && discardEdits())
                        selectNode(n);
                });
            a->setCheckable(true);
            a->setChecked(selected() == n);
            a->setProperty("glyph", "Server");
            if (ms > 0)
                a->setProperty("detail", QString("%1 ms").arg(ms));
            auto flag = ui::nodeFlag(n);
            if (!flag.isNull())
                a->setIcon(QIcon(flag));
        });
    });
    connect(nodes, &QMenu::aboutToHide, this, [nodes] {
        for (auto* sub : nodes->findChildren<QMenu*>(QString(), Qt::FindDirectChildrenOnly))
            sub->deleteLater();
    });
    auto profile = traySubmenu(menu, "订阅管理", "Cloud");
    add(profile, "配置与订阅", "trayProfile", [go] { go(Profile); });
    auto update = add(profile, "更新当前配置", "trayUpdate", [this] {
        if (busy || connected() || !discardEdits())
            return;
        if (accountFeatures().sync)
            sync();
        else if (activeSubscription >= 0)
            updateSubscription(activeSubscription);
    });
    menu->addSeparator();
    auto routes = new QActionGroup(menu);
    routes->setExclusionPolicy(QActionGroup::ExclusionPolicy::ExclusiveOptional);
    for (auto [label, target] :
         QList<QPair<QString, QString>>{{"系统代理", "system"}, {"TUN 模式", "tun"}, {"仅本地端口", "local"}}) {
        auto a = add(menu, label, "trayRoute-" + target, [this, target] { trayRoute(target); });
        a->setCheckable(true);
        a->setData(target);
        routes->addAction(a);
    }
    auto off = add(menu, "断开连接", "trayDisconnect", [this] {
        if (!busy)
            disconnectCore();
    });
    auto close = add(menu, "关闭全部连接", "trayCloseAll", [this] {
        if (!running || busy ||
            !confirm(this, "关闭全部连接", "将关闭 MaoLink 内核中的全部活动连接，应用可能自动重连。继续吗？"))
            return;
        task([this] {
            engine.closeConnections();
            return [this] { notify("已请求关闭全部连接"); };
        });
    });
    menu->addSeparator();
    auto light = add(menu, "轻量模式", "trayLight", [this] { toggleLight(); });
    light->setCheckable(true);
    auto shell = traySubmenu(menu, "终端代理", "Laptop");
    auto shellToggle = add(shell, "开启终端代理", "trayTerminalToggle", [this] {
        // Reuse the page control without rebuilding the pending port edit.
        if (page == Settings && content) {
            if (auto* toggle = content->findChild<QPushButton*>("terminalToggle")) {
                toggle->setChecked(!terminalEnabled);
                return;
            }
        }
        terminalEnabled = !terminalEnabled;
        save();
        if (!lightweight && (page == Home || page == Settings))
            render(page);
    });
    shellToggle->setCheckable(true);
    auto copy = add(shell, "复制命令", "trayCopy", [this] {
        if (terminalEnabled && !terminalProxyReady()) {
            notify(ui::caption("请先建立受保护的连接，再使用终端代理"));
            return;
        }
        QApplication::clipboard()->setText(ui::terminal::command(port, terminalShell, terminalEnabled));
        notify(terminalEnabled ? "已复制代理命令" : "已复制清除命令");
    });
    auto start = add(shell, "打开终端", "trayOpenTerminal", [this] { launchTerminal(terminalShell); });
    auto trafficPage = add(menu, "本机流量统计", "trayTraffic", [go] { go(Traffic); });
    auto logAction = add(menu, "运行日志", "trayLogs", [go] { go(Logs); });
    auto tools = traySubmenu(menu, "设置管理", "Settings");
    add(tools, "打开设置", "traySettings", [go] { go(Settings); });
    add(tools, "实时连接", "trayConnections", [go] { go(Connections); });
    add(tools, "服务模式", "trayAdvanced", [go] { go(Advanced); });
    add(tools, "自定义规则", "trayRules", [go] { go(CustomRules); });
    add(tools, "落地代理", "trayLanding", [go] { go(Landing); });
    add(tools, "网站测试与 IP", "trayNetwork", [go] { go(NetworkTools); });
    auto maintenance = tools->addSeparator();
    auto appDir = add(tools, "打开程序目录", "trayAppDir", [] {
        QDesktopServices::openUrl(QUrl::fromLocalFile(QCoreApplication::applicationDirPath()));
    });
    auto dataDir = add(tools, "打开数据目录", "trayDataDir",
                       [] { QDesktopServices::openUrl(QUrl::fromLocalFile(local::dataDir())); });
    auto restart = add(tools, "重启内核", "trayRestartCore", [this] { restartCore(); });
    auto reopen = add(tools, "重启客户端", "trayRestartApp", [this] {
        const auto image = QFileInfo(QCoreApplication::applicationFilePath()).fileName();
        if (!ml::images::shortName(image.toLower().toStdWString())) {
            notify("为兼容旧版驱动，请退出后将程序文件名恢复为 MaoLink.exe 再启动。");
            return;
        }
        if (!busy && confirm(this, "重启客户端", "退出后重新打开 MaoLink，当前代理连接将断开。继续吗？")) {
            relaunch = true;
            leave();
            if (!ending)
                relaunch = false;
        }
    });
    auto refreshMaintenance = [this, maintenance, appDir, dataDir, restart, reopen] {
        for (auto action : {maintenance, appDir, dataDir, restart, reopen})
            action->setVisible(developerOptions);
    };
    refreshMaintenance();
    menu->addSeparator();
    add(menu, "退出 MaoLink", "trayQuit", [this] { leave(); });
    auto updateHeader = [this, menu, dashboard, line, nodes] {
        dashboard->setProperty("online", connected());
        dashboard->setProperty("status", ui::caption(connected() ? "已连接" : running ? "运行中" : "未连接"));
        line->setProperty("up", "↑  " + speed(running ? stats.up : 0));
        line->setProperty("down", "↓  " + speed(running ? stats.down : 0));
        nodes->menuAction()->setProperty("detail",
                                         ready() ? ui::nodeDisplayName(selected()).simplified() : QString());
        menu->update();
    };
    connect(&pulse, &QTimer::timeout, menu, [menu, updateHeader] {
        if (menu->isVisible())
            updateHeader();
    });
    connect(menu, &QMenu::aboutToShow, this, [=, this] {
        // A very small work area can force Qt to split the popup into columns
        // wider than the screen. Reuse the existing actions and their state.
        const bool compact = trayArea().height() < 390;
        if (compact == menu->actions().contains(light)) {
            auto* from = compact ? menu : tools;
            auto* to = compact ? tools : menu;
            auto* before = compact ? tools->actions().first() : logAction;
            for (auto* action : {light, shell->menuAction(), trafficPage}) {
                from->removeAction(action);
                to->insertAction(before, action);
            }
        }
        for (auto a : menu->findChildren<QAction*>()) {
            auto source = a->property("source").toString();
            if (!source.isEmpty())
                a->setText(ui::caption(source));
        }
        updateHeader();
        const auto currentMode = effectiveMode();
        modeBox->menuAction()->setProperty("detail", ui::caption(currentMode == "rule"     ? "规则"
                                                                 : currentMode == "global" ? "全局"
                                                                                           : "直连"));
        shell->menuAction()->setProperty(
            "detail", terminalEnabled ? QStringList{"PowerShell", "CMD", "Bash"}.value(terminalShell)
                                      : ui::caption("已关闭"));
        modeBox->setEnabled(ready() && !busy);
        nodes->setEnabled(!busy);
        profile->setEnabled(!busy);
        modeGroup->setEnabled(runtime.allowDirectFallback);
        for (auto a : modeGroup->actions())
            a->setChecked(a->data().toString() == currentMode);
        routes->setEnabled(ready() && !busy);
        for (auto a : routes->actions())
            a->setChecked(connected() && a->data().toString() == route);
        close->setEnabled(running && !busy);
        light->setEnabled(!busy);
        light->setChecked(lightweight);
        off->setEnabled(running && !busy);
        off->setText(ui::caption(connected() ? "断开连接" : "停止内核"));
        update->setEnabled(!connected() && !busy && (accountFeatures().sync || activeSubscription >= 0));
        shell->setEnabled(!busy);
        shellToggle->setChecked(terminalEnabled);
        copy->setText(ui::caption(terminalEnabled ? "复制命令" : "复制清除命令"));
        start->setVisible(terminalEnabled);
        start->setEnabled(ready());
        refreshMaintenance();
        restart->setEnabled(!busy && ready());
        reopen->setEnabled(!busy);
        refreshTray();
    });
}
