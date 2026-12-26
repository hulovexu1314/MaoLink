#include "window.hpp"
#include "startup.hpp"
#include "preferences.hpp"

using namespace ui;

// Remember only an established connection. Opening a local listener to test
// nodes must not replace the target used at the next Windows sign-in.
Window::Json Window::connectionSnapshot(const std::string& type, bool dynamic) const {
    return {{"group", groupName.toStdString()},
            {"type", type},
            {"choice", choice.toStdString()},
            {"dynamic", dynamic},
            {"route", route.toStdString()},
            {"mode", mode.toStdString()},
            {"simple", simple},
            {"auto", autoOn}};
}
void Window::rememberConnection() {
    if (!connected() || stopping || ending || choice.isEmpty())
        return;
    for (const auto& group : groups) {
        if (group.name == groupName.toStdString()) {
            lastConnection =
                connectionSnapshot(group.type, autoOn || (group.type == "URLTest" && group.fixed.empty()));
            break;
        }
    }
}

bool Window::retryLoginSync() {
    if (!quietLogin || interrupted.empty() || loginAttempts >= 2 || ending || quitting)
        return false;
    log("登录时同步失败，等待网络就绪后再次尝试", Level::Warning);
    loginRetry.start(++loginAttempts == 1 ? 5000 : 15000);
    return true;
}

void Window::cancelStartupRecovery() {
    loginRetry.stop();
    interrupted.clear();
}

void Window::clearSession() {
    cancelStartupRecovery();
    stopping = true;
    if (resumeOnCrash && connected() && !save())
        notify("未能清除重连标记，请在下次启动时核对连接状态");
}

void Window::beginStartup(bool restoredProxy) {
    if (loginLaunch) {
        // A login request is independent of crash recovery and survives normal exit.
        if (!interrupted.empty())
            save();
        interrupted = connectOnLogin ? lastConnection : Json::object();
        if (!interrupted.empty()) {
            // Honour the user's current route and mode even if changed after disconnecting.
            interrupted["route"] = route.toStdString();
            interrupted["mode"] = mode.toStdString();
            loginRetry.setSingleShot(true);
            connect(&loginRetry, &QTimer::timeout, this, [this] {
                if (quietLogin && !busy && !ending && !connected() && !guardPending && !interrupted.empty())
                    sync(true);
                else
                    cancelStartupRecovery();
            });
        }
    } else if (!interrupted.empty()) {
        const bool owned = route != "system" || restoredProxy;
        // Rewrite while disconnected, before touching the network or showing TUN confirmation.
        const bool consumed = save();
        if (!resumeOnCrash || !owned || !consumed) {
            interrupted.clear();
            if (resumeOnCrash) {
                information = !owned ? "系统代理已改变，未自动重连" : "未能清除恢复记录，已取消重连";
                log(information, Level::Warning);
                notify(information);
            }
        }
    }
    const bool accountSync = accountFeatures().sync;
    if (guardPending) {
        // A direct sync cannot bootstrap a protected session. This attempt
        // belongs to startup alone, even if the service becomes available later.
        if (!accountSync || (guardConfirmed && !runtime.allowDirectFallback && ready() && !interrupted.empty())) {
            if (accountSync)
                log(ui::caption("网络保护仍在生效，先用本地配置恢复连接，断开后可同步账号"));
            recoverConnection();
        }
        cancelStartupRecovery();
        if (busy)
            return;
        if (accountSync && information.isEmpty()) {
            information = ui::caption("网络保护尚未解除，已暂停账号同步。请先检查服务并重新连接。");
            log(information, Level::Warning);
            render(page);
            notify(information);
        }
        warnPendingGuard();
        return;
    }
    if (accountSync)
        sync(true);
    else
        recoverConnection();
}

bool Window::recoverConnection() {
    if (interrupted.empty())
        return false;
    loginRetry.stop();
    Json saved = std::exchange(interrupted, Json::object());
    if (!(loginLaunch ? connectOnLogin : resumeOnCrash) || busy || ending || quitting || connected())
        return false;
    auto same = [&](const char* field, const auto& value) {
        return saved.contains(field) && saved.at(field) == value;
    };
    if (!ready() || !same("group", groupName.toStdString()) || !same("route", route.toStdString()) ||
        !same("mode", mode.toStdString()) || !same("simple", simple) || !same("auto", autoOn) ||
        !saved.contains("type") || !saved.at("type").is_string() || !saved.contains("dynamic") ||
        !saved.at("dynamic").is_boolean() ||
        (!saved.at("dynamic").get<bool>() &&
         (!saved.contains("choice") || !saved.at("choice").is_string() || saved.at("choice") == "" ||
          (!loginLaunch && (choice.isEmpty() || !same("choice", choice.toStdString())))))) {
        information = "上次的节点、代理组或配置已变化，请重新选择后连接";
        log(information, Level::Warning);
        render(page);
        notify(information);
        return true;
    }
    if (loginLaunch && route == "tun" && !allowLoginTun) {
        information = "开机自启已就绪，请在「设置管理 → 常规」确认允许自启时连接 TUN";
        log(information, Level::Warning);
        render(page);
        return true;
    }
    explicitChoice = !saved.at("dynamic").get<bool>();
    launch(true, {}, loginLaunch && route == "tun" && allowLoginTun, std::move(saved));
    return true;
}

namespace ui {
namespace {
class OptionSwitch final : public QPushButton {
  public:
    OptionSwitch(const QString& name, bool on) {
        setCheckable(true);
        setChecked(on);
        setCursor(Qt::PointingHandCursor);
        setAccessibleName(caption(name));
        setFixedSize(102, 34);
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        if (!isEnabled())
            p.setOpacity(.55);
        const bool on = isChecked(), dark = darkMode();
        const auto accent = accentTone(QColor(dark ? "#8977ff" : "#6555ed"));
        const auto ink =
            on ? accentTone(QColor(dark ? "#c2b7ff" : "#5947db")) : QColor(dark ? "#b7bfd5" : "#626f89");
        p.setPen(ink);
        QFont f = font();
        f.setPixelSize(13);
        p.setFont(f);
        p.drawText(QRect(0, 0, 52, height()), Qt::AlignRight | Qt::AlignVCenter,
                   caption(on ? "已开启" : "已关闭"));
        p.setPen(Qt::NoPen);
        p.setBrush(on ? accent : QColor(dark ? "#535c78" : "#bec6d8"));
        p.drawRoundedRect(QRectF(60, 6, 40, 22), 11, 11);
        p.setBrush(Qt::white);
        p.drawEllipse(QRectF(on ? 80 : 62, 8, 18, 18));
        if (underMouse() || hasFocus()) {
            p.setPen(QPen(accent, 1));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(QRectF(58.5, 4.5, 43, 25), 12.5, 12.5);
        }
    }
};
} // namespace
QPushButton* optionSwitch(QString name, QString id, bool on, std::function<void(bool)> fn) {
    auto* control = new OptionSwitch(name, on);
    control->setObjectName(id);
    if (fn)
        QObject::connect(control, &QPushButton::clicked, control, std::move(fn));
    return control;
}
} // namespace ui

void Window::startOnLogin(QVBoxLayout* layout) {
    using namespace ml::startup;
    const auto status = network
                            ? Status{startupMock, startupMock, false, false, true, "登录 Windows 后静默启动到托盘"}
                            : inspect();
    auto bar = row();
    layout->addLayout(bar);
    bar->addWidget(titleBlock("Power", "开机自启", status.detail), 1);
    auto apply = [this, status](bool enable) {
        try {
            if (network)
                startupMock = enable;
            else {
                if (status.oldPath &&
                    !confirm(this, "开机自启",
                             enable ? "检测到旧启动项，改用当前版本并静默启动到托盘？" : "移除旧的开机启动项？")) {
                    render(Settings);
                    return;
                }
                ml::startup::setEnabled(enable, status.oldPath);
            }
            if (!enable && allowLoginTun) {
                allowLoginTun = false;
                save();
            }
            notify(enable ? "已开启开机自启" : "已关闭开机自启");
        } catch (const std::exception& e) {
            notify(QString::fromUtf8(e.what()));
        }
        render(Settings);
    };
    if (status.blocked) {
        bar->addWidget(button(
            "启动应用", [] { QDesktopServices::openUrl(QUrl("ms-settings:startupapps")); }, "subtle",
            "ExternalLink"));
    }
    if (status.registered && (status.oldPath || status.blocked))
        bar->addWidget(button("移除启动项", [apply] { apply(false); }, "text"));
    auto toggle = optionSwitch("开机自启", "startup", status.enabled, apply);
    toggle->setEnabled(status.canChange && !status.blocked);
    bar->addWidget(toggle);
    layout->addWidget(rule());
    auto connection = row();
    layout->addLayout(connection);
    const bool tun = route == "tun";
    connection->addWidget(titleBlock("Waypoints", "自启时自动连接",
                                     !status.enabled ? "开启开机自启后可用"
                                     : tun           ? "请预先确认 TUN，权限不足时保持断开，不弹窗"
                                                     : "连接上次使用的节点，自动组沿用选线策略"),
                          1);
    auto automatic =
        optionSwitch("自启时自动连接", "connectOnLogin",
                     status.enabled && connectOnLogin && (!tun || allowLoginTun), [this, tun](bool on) {
                         if (on && tun &&
                             !confirm(this, "允许自启时连接 TUN",
                                      "登录 Windows "
                                      "后将自动连接上次节点，启用虚拟网卡并调整系统路由。需要服务模式或管理员权限和可用"
                                      "驱动，启动时不会请求提权。是否允许？")) {
                             render(Settings);
                             return;
                         }
                         const bool old = connectOnLogin, previousTun = allowLoginTun;
                         connectOnLogin = on;
                         allowLoginTun = on && tun;
                         if (!save()) {
                             connectOnLogin = old;
                             allowLoginTun = previousTun;
                             render(Settings);
                             return;
                         }
                         notify(on ? "开机自启时将自动连接上次使用的节点" : "开机自启时仅进入托盘");
                     });
    automatic->setEnabled(status.enabled);
    connection->addWidget(automatic);
    layout->addWidget(rule());
    auto restore = row();
    layout->addLayout(restore);
    restore->addWidget(titleBlock("RefreshCw", "异常退出后重连", "仅恢复意外中断的连接，TUN 仍需确认"), 1);
    restore->addWidget(optionSwitch("异常退出后重连", "resumeOnCrash", resumeOnCrash, [this](bool on) {
        resumeOnCrash = on;
        if (!save()) {
            resumeOnCrash = !on;
            render(Settings);
            return;
        }
        notify(on ? "已开启。正常退出或主动断开后不会自动连接" : "已关闭异常退出后重连");
    }));
}

void Window::paintEvent(QPaintEvent*) {
    ui::paintGlass(this, glass);
}
void Window::updateGlass() {
    setProperty("glass", glass);
    update();
    rim->update();
}
