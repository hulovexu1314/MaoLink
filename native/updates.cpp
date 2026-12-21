#include "window.hpp"
#include "preferences.hpp"
#include "service_mode.hpp"

using namespace ui;

namespace {
QString directory() {
    return local::dataDir() + "/CoreUpdates";
}
bool persist(bool enabled, qint64 last) {
    try {
        QSettings s(local::dataDir() + "/appearance.ini", QSettings::IniFormat);
        s.setValue("coreAutoUpgrade", enabled);
        s.setValue("coreLastCheck", last);
        s.sync();
        return s.status() == QSettings::NoError;
    } catch (...) {
        return false;
    }
}
} // namespace

void Window::loadUpdates() {
    try {
        QSettings settings(local::dataDir() + "/appearance.ini", QSettings::IniFormat);
        autoUpgrade = settings.value("coreAutoUpgrade", false).toBool();
        lastCheck = settings.value("coreLastCheck", 0).toLongLong();
        installed = ml::core::load(directory());
    } catch (...) {
        coreStatus = "本地更新记录无效，已使用内置内核";
        log(coreStatus, Level::Warning);
    }
    auto daily = [this] {
        auto now = QDateTime::currentSecsSinceEpoch();
        if (!ending && autoUpgrade && (now < lastCheck || now - lastCheck >= 86400))
            checkUpdate(false);
    };
    QTimer::singleShot(15000, this, daily);
    connect(&updateTimer, &QTimer::timeout, this, daily);
    updateTimer.start(3600000);
    connect(&progressTimer, &QTimer::timeout, this, &Window::refreshUpdate);
}
void Window::refreshUpdate() {
    if (page != Settings || !content || lightweight)
        return;
    const bool service = !network && ml::serviceMode::enabled();
    const bool pending = running && !service && installed.version() != activeCore;
    const auto version = service ? QString::fromLatin1(ml::bundledCoreVersion)
                         : running ? activeCore
                                   : installed.version();
    if (auto l = content->findChild<QLabel*>("coreCurrent"))
        l->setText("Mihomo  " + version);
    if (auto line = content->findChild<QLabel*>("coreUpdateHint")) {
        QString hint = coreStatus;
        const auto percent = upgradeProgress.percent.load();
        if (checking && upgradeProgress.cancelled)
            hint = "正在取消更新…";
        else if (checking && percent == 100)
            hint = "正在校验文件并测试内核…";
        else if (checking && percent >= 0)
            hint = QString("正在下载官方稳定版  ·  %1%").arg(percent);
        if (pending && !checking)
            hint = installed.version() + " 已就绪，下次启动内核时切换";
        if (service) {
            const auto note = "服务模式使用内置版本。更新仅适用于用户模式（" + installed.version() + "）。";
            hint = hint.isEmpty() ? note : note + "\n" + hint;
        }
        if (hint.isEmpty())
            hint = installed.bundled() ? "Windows x64  ·  内置稳定版" : "Windows x64  ·  官方稳定版";
        line->setText(hint);
    }
    if (auto b = content->findChild<QPushButton*>("coreCheck"))
        b->setVisible(!checking);
    if (auto b = content->findChild<QPushButton*>("coreCancel")) {
        b->setVisible(checking);
        b->setEnabled(!upgradeProgress.cancelled && upgradeProgress.percent < 100);
    }
    if (auto b = content->findChild<QPushButton*>("coreRollback"))
        b->setVisible(!checking && !installed.bundled());
    if (auto b = content->findChild<QPushButton*>("coreApply"))
        b->setVisible(!checking && pending);
    if (auto b = content->findChild<QPushButton*>("coreAuto")) {
        b->setChecked(autoUpgrade);
        b->setEnabled(!checking);
    }
}
void Window::coreControls(QVBoxLayout* panel) {
    auto head = row();
    panel->addLayout(head);
    auto pic = label("", "tile");
    pic->setAlignment(Qt::AlignCenter);
    pic->setFixedSize(36, 36);
    ui::setGlyph(pic, "Cpu", 20);
    head->addWidget(pic);
    auto info = column(nullptr, 3);
    head->addLayout(info, 1);
    auto title = label("", "strong");
    title->setObjectName("coreCurrent");
    info->addWidget(title);
    auto status = label("", "muted", true);
    status->setObjectName("coreUpdateHint");
    info->addWidget(status);
    head->addWidget(button("恢复内置", [this] { rollbackCore(false); }, "text", {}, "coreRollback"));
    head->addWidget(button("重启内核", [this] { restartCore(); }, "primary", {}, "coreApply"));
    head->addWidget(button("检查更新", [this] { checkUpdate(true); }, "subtle", "RefreshCw", "coreCheck"));
    head->addWidget(button(
        "取消更新",
        [this] {
            upgradeProgress.cancelled = true;
            refreshUpdate();
        },
        "subtle", "X", "coreCancel"));
    panel->addWidget(rule());
    auto options = row();
    panel->addLayout(options);
    options->addWidget(
        titleBlock("CloudDownload", "自动更新内核", "每天检查官方稳定版，下载校验后，下次以用户模式启动时生效"), 1);
    options->addWidget(optionSwitch("自动更新内核", "coreAuto", autoUpgrade, [this](bool on) {
        if (!network && !persist(on, lastCheck)) {
            refreshUpdate();
            notify("无法保存自动更新设置");
            return;
        }
        autoUpgrade = on;
        if (on)
            checkUpdate(false);
        else
            notify("已关闭内核自动更新");
    }));
    refreshUpdate();
}
void Window::checkUpdate(bool manual) {
    if (checking || ending || useConcord)
        return;
    if (network) {
        coreStatus = "离线检查，未访问 GitHub";
        refreshUpdate();
        return;
    }
    checking = true;
    upgradeProgress.cancelled = false;
    upgradeProgress.percent = -1;
    progressTimer.start(300);
    coreStatus = "正在检查官方稳定版…";
    refreshUpdate();
    lastCheck = QDateTime::currentSecsSinceEpoch();
    persist(autoUpgrade, lastCheck);
    task(
        [this, manual, previous = installed] {
            auto result = ml::core::update(directory(), previous, upgradeProgress);
            return [this, manual, previous, result] {
                progressTimer.stop();
                checking = false;
                const auto upgraded = result.version() != previous.version();
                if (installed.version() != previous.version()) {
                    if (upgraded && installed.bundled()) {
                        try {
                            ml::core::reset(directory());
                        } catch (...) {
                        }
                    }
                    refreshUpdate();
                    return;
                }
                installed = result;
                coreStatus = upgraded ? "已通过校验，" + installed.version() + " 已就绪" : "已是最新稳定版";
                log("Mihomo " + installed.version() + " · " + coreStatus);
                refreshUpdate();
                if (upgraded || manual) {
                    if (ml::serviceMode::enabled())
                        notify("用户模式  ·  " + coreStatus);
                    else
                        notify(upgraded && running ? "内核更新已就绪，下次启动内核时生效，当前连接保持运行"
                                                   : coreStatus);
                }
            };
        },
        [this, manual](QString error) {
            progressTimer.stop();
            checking = false;
            if (upgradeProgress.cancelled)
                error = "已取消内核更新";
            coreStatus = error;
            log("内核更新未完成 · " + error, Level::Warning);
            refreshUpdate();
            if (manual)
                notify(error);
        },
        false);
}
void Window::rollbackCore(bool failed) {
    if (!failed && (checking || installed.bundled() ||
                    !confirm(this, "恢复内置内核",
                             "将用户模式恢复到随包的 Mihomo " + QString(ml::bundledCoreVersion) +
                                 " 并关闭自动更新？现有连接保持运行，下次以用户模式启动时生效。")))
        return;
    bool ok = true;
    if (!network) {
        try {
            ml::core::reset(directory());
        } catch (...) {
            ok = false;
        }
        if (!persist(false, lastCheck))
            ok = false;
    }
    autoUpgrade = false;
    installed = {};
    coreStatus = failed ? "更新版启动失败，已回退到内置内核" : "已选择内置内核";
    if (!ok)
        coreStatus += "，仅本次生效，请检查目录权限";
    log(coreStatus);
    refreshUpdate();
    notify(coreStatus);
}
