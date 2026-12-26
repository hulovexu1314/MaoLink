#include "window.hpp"
#include "preferences.hpp"
#include "service_mode.hpp"
#include <windowsx.h>
using namespace ui;

Window::Window(account::Transport transport, bool login)
    : network(std::move(transport)), loginLaunch(login), quietLogin(login) {
    setWindowFlags(Qt::Window | Qt::FramelessWindowHint | Qt::WindowMinMaxButtonsHint | Qt::WindowSystemMenuHint);
    setWindowTitle("MaoLink");
    setObjectName("root");
    setAttribute(Qt::WA_TranslucentBackground);
    setAutoFillBackground(false);
    resize(960, 650);
    setMinimumSize(840, 570);
    if (QGuiApplication::platformName() == "windows")
        fitWorkArea();
    workers.setMaxThreadCount(5);
    probes.setMaxThreadCount(5);
    column(this, 0, 1, 1);
    rim = ui::createRim(this);
    caption = new QWidget(this);
    // Pages are rebuilt on navigation. A single filter handles both current
    // and future child widgets without covering any of them with a drag layer.
    qApp->installEventFilter(this);
    auto h = row(caption, 0);
    h->addStretch();
    auto add = [&](QString name, QString ic, QString tip, Done fn) {
        auto b = button("", fn, "cap", ic, name);
        b->setFixedSize(42, 32);
        b->setToolTip(tip);
        b->setAccessibleName(tip);
        h->addWidget(b);
    };
    add("min", "Minus", "最小化", [this] { showMinimized(); });
    add("max", "Square", "最大化 / 还原", [this] { isMaximized() ? showNormal() : showMaximized(); });
    add("close", "X", "关闭", [this] { close(); });
    toast = label("", {}, true);
    toast->setParent(this);
    toast->setObjectName("toast");
    toast->setMaximumWidth(680);
    toast->hide();
    notification.setSingleShot(true);
    connect(&notification, &QTimer::timeout, toast, &QLabel::hide);
    pulse.setInterval(1200);
    sortRefresh.setSingleShot(true);
    sortRefresh.setInterval(500);
    connect(&sortRefresh, &QTimer::timeout, this, [this] {
        if (gridArea && sort)
            reorderGrid();
    });
    connect(&pulse, &QTimer::timeout, this, &Window::tick);
    repeat.setSingleShot(true);
    connect(&repeat, &QTimer::timeout, this, [this] {
        if (autoOn && running)
            measure(true);
    });
    bool restoredProxy = false;
    ui::loadPreferences(!network);
    if (!network) {
        traffic.load();
        loadUpdates();
        loadRuntime();
        reconcileGuard();
        if (guardPending)
            log(guardConfirmed ? "检测到上次的网络保护规则，重新连接或主动解除后才能恢复网络"
                               : "无法核对上次的网络保护状态，请在设置管理中检查服务", Level::Warning);
        try {
            QSettings prefs(local::dataDir() + "/appearance.ini", QSettings::IniFormat);
            developerOptions = prefs.value("developerOptions", false).toBool();
            useConcord = developerOptions && prefs.value("coreBackend").toString() == "concord";
            glass = prefs.value("glass", true).toBool();
            sidebarCollapsed = prefs.value("sidebarCollapsed", width() < 840).toBool();
            homeModules = prefs.value("homeModules", int(DefaultHome)).toInt() & (DefaultHome | HomeFlows);
            if (!(homeModules & HomeStats))
                homeModules &= ~HomeChart;
            themeSchedule.read(prefs);
            const auto saved = prefs.value("theme").toString();
            if (saved == "light" || saved == "dark")
                appearance = saved;
        } catch (...) {
        }
        initTheme();
        installTray();
        const auto warn = [this](QString message) {
            log(message, Level::Warning);
            if (quietLogin)
                information = message;
            else
                QMessageBox::warning(this, "MaoLink", message);
        };
        try {
            restoredProxy = local::restoreProxy(loginLaunch);
        } catch (...) {
            warn("自动恢复系统代理失败，请检查 Windows 代理设置。");
        }
        loadProfile();
    }
    updateGlass();
    log("MaoLink " + QCoreApplication::applicationVersion() + " 已启动 · " + coreName());
    render(ready() ? Home : Profile);
    pulse.start();
    if (!network && !profileBlocked)
        QTimer::singleShot(0, this, [this, restoredProxy] { beginStartup(restoredProxy); });
    else if (!network && guardPending)
        warnPendingGuard(); // A failed profile read also prevents automatic recovery.
}
void Window::installTray() {
    if (ending || tray || network)
        return;
    if (!QSystemTrayIcon::isSystemTrayAvailable()) {
        // Explorer can still be initializing when Windows runs the login entry.
        if (loginLaunch)
            QTimer::singleShot(3000, this, &Window::installTray);
        return;
    }
    tray = new QSystemTrayIcon(windowIcon(), this);
    tray->setToolTip("MaoLink");
    auto menu = new QMenu(this);
    setupTray(menu);
    tray->show();
    connect(tray, &QSystemTrayIcon::activated, this, [this](auto reason) {
        if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick)
            activate();
    });

    refreshTray();
    if (guardWarningQueued)
        warnPendingGuard();
    if (loginLaunch && autoLight && !isVisible())
        idleLight.start();
}

void Window::openAtStartup() {
    if (!loginLaunch) {
        show();
        return;
    }
    // Register a hidden HWND for a later manual launch, without ever mapping the dashboard.
    (void)winId();
    if (autoLight && tray)
        idleLight.start();
    refreshTray();
}

unsigned int Window::activationMessage() {
    static const UINT message = RegisterWindowMessageW(L"MaoLink.Desktop.Cpp.Activate.v1");
    return message;
}

Window::~Window() {
    qApp->removeEventFilter(this);
    if (content)
        content->hide();
    ending = true;
    upgradeProgress.cancelled = true;
    traffic.save();
    workers.waitForDone();
    if (!network) {
        try {
            local::restoreProxy();
        } catch (...) {
        }
    }
    engine.stop();
    probes.waitForDone();
}
void Window::activate() {
    if (ending)
        return;
    if (isMinimized())
        showNormal();
    else
        show();
    raise();
    activateWindow();
}
void Window::fitWorkArea() {
    if (!screen())
        return;
    // Work in logical units. Only the Win32 hit test below uses native screen pixels.
    const auto area = screen()->availableGeometry();
    setMinimumSize(QSize(840, 570).boundedTo(area.size()));
    if (isMaximized() || isMinimized())
        return;
    resize(size().boundedTo(area.size()));
    if (isVisible() && !QApplication::mouseButtons())
        move(std::clamp(x(), area.left(), std::max(area.left(), area.right() - width() + 1)),
             std::clamp(y(), area.top(), std::max(area.top(), area.bottom() - height() + 1)));
}
void Window::resizeEvent(QResizeEvent* e) {
    QWidget::resizeEvent(e);
    const int controlsWidth = caption->sizeHint().width();
    caption->setGeometry(width() - controlsWidth - 4, 1, controlsWidth, 32);
    rim->setGeometry(rect());
    if (content)
        ui::clipWindow(content, size(), isMaximized());
    if (content && page <= Reset)
        if (auto* art = content->findChild<QWidget*>("loginIllustration"))
            art->setVisible(width() >= 780);
    if (page == Nodes && gridArea && nodeColumns(e->oldSize().width()) != nodeColumns(width()))
        drawGrid();
    if (toast->isVisible())
        toast->move((width() - toast->width()) / 2, height() - toast->height() - 34);
}
bool Window::nativeEvent(const QByteArray& type, void* message, qintptr* result) {
    const auto* msg = static_cast<const MSG*>(message);
    if (msg->message && msg->message == activationMessage()) {
        if (!ending)
            activate();
        *result = 1;
        return true;
    }
    if (appearance == "auto" && !network &&
        (msg->message == WM_SETTINGCHANGE || msg->message == WM_THEMECHANGED || msg->message == WM_TIMECHANGE ||
         msg->message == WM_POWERBROADCAST))
        QTimer::singleShot(0, this, [this] { refreshTheme(); });
    if (msg->message == WM_NCHITTEST && !isMaximized()) {
        RECT bounds{};
        GetWindowRect(msg->hwnd, &bounds);
        const int x = GET_X_LPARAM(msg->lParam), y = GET_Y_LPARAM(msg->lParam),
                  edge = qRound(5 * devicePixelRatioF());
        const bool left = x < bounds.left + edge, right = x >= bounds.right - edge;
        const bool top = y < bounds.top + edge, bottom = y >= bounds.bottom - edge;
        if (top || bottom || left || right) {
            *result = top      ? (left    ? HTTOPLEFT
                                  : right ? HTTOPRIGHT
                                          : HTTOP)
                      : bottom ? (left    ? HTBOTTOMLEFT
                                  : right ? HTBOTTOMRIGHT
                                          : HTBOTTOM)
                      : left   ? HTLEFT
                               : HTRIGHT;
            return true;
        }
    }
    return QWidget::nativeEvent(type, message, result);
}
bool Window::canDrag(QWidget* target) {
    if (!target)
        return false;
    for (auto* w = target; w; w = w->parentWidget()) {
        // Check ancestors too: a button may contain labels, and text editors
        // deliver mouse events to their own viewport. Ordinary scroll areas
        // still allow dragging on the canvas between controls.
        if (qobject_cast<QAbstractButton*>(w) || qobject_cast<QLineEdit*>(w) ||
            qobject_cast<QAbstractSpinBox*>(w) || qobject_cast<QComboBox*>(w) ||
            qobject_cast<QAbstractSlider*>(w) || qobject_cast<QMenu*>(w) || qobject_cast<QMenuBar*>(w) ||
            qobject_cast<QTabBar*>(w) || qobject_cast<QSplitterHandle*>(w) || qobject_cast<QSizeGrip*>(w) ||
            (qobject_cast<QAbstractScrollArea*>(w) && !qobject_cast<QScrollArea*>(w)))
            return false;
        if (auto* text = qobject_cast<QLabel*>(w)) {
            auto flags = text->textInteractionFlags();
            if ((flags & (Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard)) ||
                text->openExternalLinks() ||
                (flags.testFlag(Qt::LinksAccessibleByMouse) && text->textFormat() != Qt::PlainText &&
                 text->text().contains("<a ", Qt::CaseInsensitive)))
                return false;
        }
        if (w->cursor().shape() == Qt::PointingHandCursor)
            return false;
        if (w->isWindow())
            break;
    }
    return true;
}
bool Window::eventFilter(QObject* obj, QEvent* e) {
    if (obj == this && (e->type() == QEvent::DevicePixelRatioChange || e->type() == QEvent::ScreenChangeInternal ||
                        e->type() == QEvent::WindowStateChange)
        && QGuiApplication::platformName() == "windows") {
        // Let Qt apply the suggested WM_DPICHANGED geometry before fitting the new monitor.
        QTimer::singleShot(0, this, &Window::fitWorkArea);
    }
    if (e->type() != QEvent::MouseButtonPress && e->type() != QEvent::MouseButtonDblClick)
        return QWidget::eventFilter(obj, e);
    auto* widget = qobject_cast<QWidget*>(obj);
    auto* mouse = static_cast<QMouseEvent*>(e);
    if (!widget || widget->window() != this || mouse->button() != Qt::LeftButton ||
        QApplication::activePopupWidget() || !canDrag(widget))
        return false;
    auto point = mapFromGlobal(mouse->globalPosition().toPoint());
    // An ignored or disabled control can propagate the press to a draggable
    // parent. Keep the actual hit target authoritative in that case.
    if (auto* hit = childAt(point); hit && hit != widget && !canDrag(hit))
        return false;
    if (e->type() == QEvent::MouseButtonDblClick) {
        if (point.y() >= caption->height())
            return false;
        isMaximized() ? showNormal() : showMaximized();
        return true;
    }
    return windowHandle() && windowHandle()->startSystemMove();
}
void Window::closeEvent(QCloseEvent* e) {
    e->ignore();
    if (closeBehavior == "tray" && tray && !quitting)
        hide();
    else if ((closeBehavior == "minimize" || closeBehavior == "tray") && !quitting)
        showMinimized();
    else
        leave();
}
void Window::leave() {
    if (ending)
        return;
    if (busy) {
        quitting = true;
        notify("正在完成当前操作，随后退出");
        return;
    }
    // Clear a deferred exit before opening a dialog with its own event loop.
    quitting = false;
    if (!discardEdits())
        return;
    ending = true;
    cancelMeasure();
    pulse.stop();
    try {
        if (!network)
            local::restoreProxy();
    } catch (...) {
        if (!confirm(this, "系统代理", "未能恢复 Windows 系统代理，仍然退出吗？")) {
            ending = quitting = false;
            pulse.start();
            return;
        }
    }
    upgradeProgress.cancelled = true;
    clearSession();
    hide();
    if (tray)
        tray->hide();
    auto finish = [this] {
        if (guardPending) {
            try {
                ml::serviceMode::releaseGuard();
                recordGuard(false);
            } catch (...) {
                QMessageBox::warning(this, "网络保护", "网络保护仍可能生效。重新启动匹配版本的服务后，可在设置管理中解除保护。");
            }
        }
        qApp->quit();
    };
    if (!engine.running()) {
        engine.stop();
        finish();
        return;
    }
    // Preserve the tail of the last interval without waiting on the UI thread.
    auto* final = new QFutureWatcher<std::optional<ml::Stats>>(this);
    connect(final, &QFutureWatcherBase::finished, this, [this, final, finish] {
        if (const auto last = final->result())
            traffic.sample(*last);
        final->deleteLater();
        finish();
    });
    final->setFuture(QtConcurrent::run(&workers, [this] {
        std::optional<ml::Stats> last;
        try {
            last = engine.stats();
        } catch (...) {
        }
        engine.stop();
        return last;
    }));
}
void Window::notify(QString message) {
    if (message.isEmpty())
        return;
    if (quietLogin && !isVisible()) {
        if (logs.isEmpty() || !logs.first().endsWith(message))
            log(message);
        return;
    }
    if (!isVisible() && tray && !ending) {
        tray->showMessage("MaoLink", message, QSystemTrayIcon::Information, 3500);
        return;
    }
    toast->setText(message);
    toast->adjustSize();
    toast->move((width() - toast->width()) / 2, height() - toast->height() - 34);
    toast->show();
    toast->raise();
    notification.start(4300);
}

void Window::task(Work work, Failure failure, bool exclusive, QThreadPool* queue) {
    if (ending)
        return;
    if (exclusive) {
        if (busy) {
            if (failure)
                failure("请等待上一个操作完成");
            return;
        }
        busy = true;
        content->setEnabled(false);
        setCursor(Qt::BusyCursor);
    }
    using Outcome = std::pair<Done, QString>;
    auto watcher = new QFutureWatcher<Outcome>(this);
    connect(watcher, &QFutureWatcher<Outcome>::finished, this, [this, watcher, failure, exclusive] {
        auto [done, error] = watcher->result();
        watcher->deleteLater();
        if (exclusive) {
            busy = false;
            content->setEnabled(true);
            unsetCursor();
        }
        if (ending)
            return;
        if (error.isEmpty() && done) {
            try {
                done();
            } catch (...) {
                error = "本机状态保存或更新失败，请检查目录权限";
                log(error, Level::Error);
            }
        }
        if (!error.isEmpty()) {
            if (failure)
                failure(error);
            else {
                log(error, Level::Error);
                notify(error);
            }
        }
        if (quitting && !busy)
            leave();
    });
    watcher->setFuture(QtConcurrent::run(queue ? queue : &workers, [fn = std::move(work)]() -> Outcome {
        try {
            return {fn(), {}};
        } catch (const std::runtime_error& e) {
            QString detail = QString::fromUtf8(e.what()).left(220);
            if (!detail.contains(
                    QRegularExpression(R"(https?:|[a-z]:\\|@|password|token|secret|\[json\.|[a-z0-9]{26})",
                                       QRegularExpression::CaseInsensitiveOption)))
                return {{}, detail};
            // Keep the recovery action available even when the message contains
            // a sensitive group name. Do not publish the unfiltered name.
            if (detail.startsWith("订阅分流"))
                return {{}, "订阅分流加载失败，已隐藏可能包含敏感信息的详情。"};
        } catch (...) {
        }
        return {{}, "操作失败，请检查输入、文件权限或网络"};
    }));
}
void Window::render(Page next) {
    if (profileBlocked && (next == Login || next == Import || next == Register || next == Reset))
        next = Profile;
    if ((next == Devices && !accountFeatures().devices) || (next == Service && !accountFeatures().services))
        next = Profile;
    if (page != next)
        toast->hide();
    // Returning from an account tool keeps its parent open. Changing sources
    // or leaving subscription management restores the compact view.
    if (!accountActive() || (next != Profile && next != Service && next != Devices))
        accountExpanded = false;
    // Keep both unsaved editors when the settings header or an unrelated card refreshes.
    for (auto* panel : {&landingPanel, &rulePanel})
        if (page != next || lightweight || !*panel || !(*panel)->property("unsaved").toBool())
            panel->clear();
    if (page != next || lightweight) {
        networkDraft.reset();
        portDraft.reset();
    }
    page = next;
    if (content) {
        layout()->removeWidget(content);
        content->hide();
        content->deleteLater();
    }
    content = new QWidget(this);
    content->setEnabled(!busy);
    layout()->addWidget(content);
    timeView.clear();
    overviewDelay.clear();
    graph.clear();
    gridArea.clear();
    delayLabels.clear();
    sortRefresh.stop();
    logView.clear();
    logFilter.clear();
    keys.clear();
    autoLabel.clear();
    pingButton.clear();
    refreshTray();
    if (lightweight)
        return;
    if (page <= Reset)
        loginPage();
    else
        shell();
    ui::clipWindow(content, size(), isMaximized());
    caption->raise();
    toast->raise();
    rim->raise();
}
void Window::loginPage() {
    auto main = row(content, 0);
    auto art = new Brand;
    art->setObjectName("loginIllustration");
    main->addWidget(art, 45);
    art->setVisible(width() >= 780);
    auto side = surface("white");
    main->addWidget(side, 55);
    auto sideLayout = column(side, 0);
    auto pane = new QWidget;
    pane->setObjectName("entry");
    pane->setAttribute(Qt::WA_StyledBackground);
    auto area = scrolling(pane);
    area->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    area->setObjectName("loginScroll");
    sideLayout->addWidget(area);
    auto v = column(pane, 0);
    v->setContentsMargins(20, 36, 20, 12);
    v->addStretch();
    auto inner = new QWidget;
    inner->setFixedWidth(370);
    v->addWidget(inner, 0, Qt::AlignHCenter);
    auto form = column(inner, 9);
    form->addWidget(button(
                        "返回订阅", [this] { render(Profile); }, "text", "ArrowLeft", "backSubscriptions"),
                    0, Qt::AlignLeft);
    bool login = page == Login, imp = page == Import;
    form->addWidget(label(login              ? (loggedIn() ? "重新登录猫猫云" : "登录猫猫云")
                          : imp              ? "导入订阅"
                          : page == Register ? "注册猫猫云账号"
                                             : "重置密码",
                          "entry"));
    form->addWidget(label(login ? "登录后将账号配置导入订阅。点击连接后才会启用代理。"
                          : imp ? "无需账号，直接使用已有的订阅或配置。"
                                : "填写邮箱和验证码，完成账号验证。",
                          "muted", true));
    form->addSpacing(7);
    if (!login && !imp)
        form->addWidget(button("返回登录", [this] { render(Login); }, "text", "ArrowLeft"), 0, Qt::AlignLeft);
    if (imp)
        importer(form);
    else {
        auto field = [&](QString id, QString prompt, QString placeholder, QString ic, QString value = {}) {
            auto e = input(placeholder, ic, value);
            e->setObjectName(id);
            e->setFixedHeight(login ? 40 : 36);
            form->addSpacing(login ? 3 : 0);
            form->addWidget(label(prompt));
            form->addWidget(e);
            return e;
        };
        auto mail = field("email", "邮箱地址", "请输入邮箱地址", "Mail", email);
        QLineEdit *code = nullptr, *invite = nullptr;
        QPushButton* verify = nullptr;
        if (!login) {
            auto h = row();
            code = input("邮箱验证码", "ShieldCheck");
            code->setObjectName("code");
            h->addWidget(code);
            verify = button("发送验证码", {}, "text");
            h->addWidget(verify);
            form->addLayout(h);
        }
        auto pass =
            field("password", login ? "密码" : "新密码", login ? "请输入密码" : "设置新密码", "LockKeyhole");
        pass->setEchoMode(QLineEdit::Password);
        auto eye = pass->addAction(icon("Eye", "#848eaa"), QLineEdit::TrailingPosition);
        connect(eye, &QAction::triggered, pass, [pass] {
            pass->setEchoMode(pass->echoMode() == QLineEdit::Password ? QLineEdit::Normal : QLineEdit::Password);
        });
        if (page == Register)
            invite = field("invite", "邀请码（选填）", "请输入邀请码", "Users");
        if (login) {
            auto links = row();
            const auto features = ml::maomaoyun().capabilities();
            if (features.registration)
                links->addWidget(button("注册账号", [this] { render(Register); }, "text"));
            links->addStretch();
            if (features.recovery)
                links->addWidget(button("忘记密码？", [this] { render(Reset); }, "text"));
            form->addLayout(links);
        }
        auto send = button(login              ? "登录"
                           : page == Register ? "注册账号"
                                              : "重置密码",
                           {}, "primary", "ArrowRight", "submit");
        send->setLayoutDirection(Qt::RightToLeft);
        form->addWidget(send);
        form->addSpacing(5);
        auto host = label(base.isEmpty() ? "自动选择 API 地址" : QUrl(base).host(), "muted");
        host->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        auto config = new QWidget;
        auto endpoint = input("https://…", {}, base);
        endpoint->setObjectName("endpoint");
        auto address = row();
        auto globe = label("");
        ui::setGlyph(globe, "Globe2", 16, "#8590ac");
        address->addWidget(globe);
        address->addWidget(host, 1);
        address->addWidget(button(
            "设置", [config] { config->setVisible(config->isHidden()); }, "text", "SlidersHorizontal", "api"));
        form->addLayout(address);
        auto edit = row(config);
        edit->addWidget(endpoint, 1);
        auto discover = [this, host, endpoint, config](Done next) {
            host->setText("正在检测服务地址…");
            task(
                [=, this] {
                    auto addr = QString::fromStdWString(ml::maomaoyun().discover(network));
                    return [=] {
                        endpoint->setText(addr);
                        host->setText(QUrl(addr).host());
                        if (next)
                            next();
                    };
                },
                [=, this](QString e) {
                    config->show();
                    host->setText("未找到可用服务");
                    notify(e);
                });
        };
        edit->addWidget(button("检测", [discover] { discover({}); }, "subtle", "RefreshCw"));
        config->hide();
        form->addWidget(config);
        auto submit = [=, this](bool verifyOnly) {
            if (busy)
                return;
            auto addressText = mail->text().trimmed();
            if (!addressText.contains(QRegularExpression(R"(^[^\s@]+@[^\s@]+\.[^\s@]+$)"))) {
                notify("请填写有效的邮箱");
                return;
            }
            if (!verifyOnly && pass->text().isEmpty()) {
                notify("请输入密码");
                return;
            }
            auto submitNow = [=, this] {
                auto url = endpoint->text().trimmed();
                if (!url.startsWith("https://") || QUrl(url).host().isEmpty()) {
                    notify("请填写有效的 HTTPS 地址");
                    return;
                }
                if (url != base && !confirm(this, "确认服务地址",
                                            "请确认信任 " + QUrl(url).authority() + "，账号信息将提交到此服务。"))
                    return;
                auto password = pass->text();
                if (login) {
                    task([this, url, addressText, password] {
                        auto r = ml::maomaoyun().login(url.toStdWString(), addressText.toStdWString(),
                                                       password.toStdWString(), network);
                        return [this, r = std::move(r), url, addressText]() mutable {
                            accept(std::move(r), true, {}, url, addressText);
                        };
                    });
                    return;
                }
                auto op = verifyOnly ? "verify" : page == Register ? "register" : "forget";
                Json args = {{"email", addressText.toStdString()}};
                if (!verifyOnly) {
                    if (code->text().trimmed().isEmpty()) {
                        notify("请输入邮箱验证码");
                        return;
                    }
                    if (!confirm(this, "确认提交", page == Register ? "确认注册这个账号？" : "确认重置密码？"))
                        return;
                    args["email_code"] = code->text().trimmed().toStdString();
                    args["password"] = password.toStdString();
                    if (invite)
                        args["invite_code"] = invite->text().trimmed().toStdString();
                }
                task([=, this] {
                    ml::maomaoyun().service(url.toStdWString(), {}, op, args, network);
                    return [=, this] {
                        if (!loggedIn())
                            base = url;
                        if (!verifyOnly)
                            render(Login);
                        notify(verifyOnly ? "已请求验证码，请查看邮箱" : "已提交，请使用密码登录");
                    };
                });
            };
            if (endpoint->text().trimmed().isEmpty())
                discover(submitNow);
            else
                submitNow();
        };
        connect(send, &QPushButton::clicked, send, [submit] { submit(false); });
        connect(pass, &QLineEdit::returnPressed, send, &QPushButton::click);
        if (verify)
            connect(verify, &QPushButton::clicked, verify, [submit] { submit(true); });
    }
    v->addStretch();
    v->addWidget(label("MaoLink " + QCoreApplication::applicationVersion() + "  ·  Windows x64", "small"), 0,
                 Qt::AlignHCenter);
}
