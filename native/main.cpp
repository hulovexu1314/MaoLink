#include "window.hpp"
#include "startup.hpp"
#include "service_mode.hpp"
#include "package.hpp"
#include "windows_checks.hpp"
#include "service_probe.hpp"
#ifdef MAOLINK_STANDALONE
#include "standalone.hpp"
#endif
#include <windows.h>
#include "regression_checks.hpp"

#ifdef MAOLINK_STANDALONE
namespace {
bool prepareComponents(QString* error) {
    // The service installer independently derives this path from the calling
    // process token and the running desktop image. Never trust a path argument.
    QFile exe(QCoreApplication::applicationFilePath());
    QCryptographicHash digest(QCryptographicHash::Sha256);
    const auto base = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if (base.isEmpty() || !exe.open(QIODevice::ReadOnly) || !digest.addData(&exe)) {
        *error = "无法读取客户端或访问本机组件目录。";
        return false;
    }
    ml::package::componentRoot = base + "/bundles/" + QString::fromLatin1(digest.result().toHex());
    return standalone::prepare(ml::package::root(), error);
}
} // namespace
#endif

int main(int argc, char** argv) {
    QGuiApplication::setHighDpiScaleFactorRoundingPolicy(Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);
    QApplication app(argc, argv);
    app.setApplicationName("MaoLink");
    app.setApplicationVersion("2.7.0");
    app.setQuitOnLastWindowClosed(false);
    if (app.arguments().contains("--self-test")) {
        // Exercise the deployed Qt plugin, embedded resources, exporter and core.
        // No login, persisted state, system proxy, TUN or outbound connection.
        try {
#ifdef MAOLINK_STANDALONE
            QTemporaryDir sandbox(QDir::tempPath() + "/MaoLink 独立测试-XXXXXX");
            if (!sandbox.isValid())
                return 8;
            ml::package::componentRoot = sandbox.path() + "/components";
            const auto root = ml::package::root();
            if (!standalone::prepare(root) ||
                QFile::exists(root + "/core/sing-box.exe") ||
                !QFile::exists(root + "/core/" + QString::fromWCharArray(ml::ConcordBackend::executable)) ||
                !QFile::exists(root + "/licenses/Qt-NOTICE.txt") || !QFile::exists(root + "/licenses/Wintun.txt"))
                return 9;
            QFile broken(root + "/core/geosite.dat");
            if (!broken.open(QIODevice::WriteOnly | QIODevice::Truncate))
                return 10;
            broken.close();
            if (!standalone::prepare(root) || broken.size() < 1024)
                return 11;
#endif
            ui::style();
            Window test([](const account::Request&) -> std::string { throw std::runtime_error("offline"); }, true);
            test.openAtStartup();
            QApplication::processEvents();
            if (test.isVisible())
                return 5;
            if (QGuiApplication::platformName() == "windows") {
                auto hwnd = reinterpret_cast<HWND>(test.winId());
                wchar_t title[64]{};
                if (!IsWindow(hwnd) || IsWindowVisible(hwnd) || !GetWindowTextW(hwnd, title, 64) ||
                    QString::fromWCharArray(title) != "MaoLink")
                    return 6;
                if (!AreDpiAwarenessContextsEqual(GetWindowDpiAwarenessContext(hwnd),
                                                   DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2))
                    return 12;
                RECT r{};
                if (!GetWindowRect(hwnd, &r) ||
                    SendMessageW(hwnd, WM_NCHITTEST, 0, MAKELPARAM(r.left + 1, r.top + 1)) != HTTOPLEFT ||
                    SendMessageW(hwnd, WM_NCHITTEST, 0, MAKELPARAM(r.right - 2, r.bottom - 2)) != HTBOTTOMRIGHT)
                    return 13;
            }
            test.setAttribute(Qt::WA_DontShowOnScreen);
            test.show();
            QApplication::processEvents();
            if (test.grab().isNull() || test.windowIcon().isNull() || !test.findChild<QPushButton*>("nav-profile"))
                return 2;
            test.render(Window::Settings);
            QApplication::processEvents();
            auto widget = [&](const char* name) { return test.content->findChild<QWidget*>(name); };
            auto press = [&](const char* name) {
                auto* target = test.content->findChild<QPushButton*>(name);
                if (!target || !target->isEnabled())
                    throw std::runtime_error("missing or disabled test button");
                target->click();
                QApplication::processEvents();
            };
            // Validate public-entry evidence, inconclusive responses and cancellation
            // without issuing any requests or touching a user's preferences.
            using ml::probe::verdict;
            if (verdict(0, 200, "<html>ChatGPT", {}) != "入口可访问" ||
                verdict(0, 200, "<html><title>Access denied | ChatGPT</title>", {}) != "拒绝访问" ||
                verdict(5, 200, "<title>DISNEY+ unavailable</title>", {}) != "无法判断" ||
                verdict(1, 200, "<html>captcha", {}) != "无法判断" ||
                verdict(3, 200, "<html>YouTube cf-chl-", {}) != "需要人机验证" ||
                verdict(0, 403, "unsupported_country_region_territory", {}) != "地区或政策限制" ||
                verdict(0, 403, {}, {}) != "拒绝访问" || verdict(1, 429, {}, {}) != "请求频率受限" ||
                verdict(3, 302, {}, "/login?from=watch") != "需要登录" ||
                verdict(3, 302, {}, "/?x=/login") != "重定向，待确认" ||
                verdict(4, 200, QByteArray(32768, 'x') + "<html>netflix", {}) != "无法判断" ||
                verdict(6, 200, {}, {}) != "响应异常" || verdict(7, 204, {}, {}) != "连通")
                return 171;
            auto settle = [&](const char* id, QString expected) {
                QElapsedTimer timer;
                timer.start();
                while (timer.elapsed() < 2500) {
                    QApplication::processEvents();
                    auto* current = test.content->findChild<QLabel*>(id);
                    if (current && current->text().contains(expected))
                        return true;
                    QThread::msleep(2);
                }
                return false;
            };
            press("oneClickCheck");
            if (!settle("checkResult", "参考站点连通"))
                return 172;
            press("probeServices");
            if (!settle("checkResult", "5 / 6") || !settle("serviceResult1", "拒绝访问"))
                return 173;
            press("serviceProbe1");
            if (!settle("checkResult", "0 / 1"))
                return 174;
            const auto previousGroup = test.groupName;
            test.groupName = "changed-during-probes";
            if (!settle("checkResult", "线路已变化") || !settle("serviceResult1", "—"))
                return 177;
            test.groupName = previousGroup;
            press("oneClickCheck");
            if (!settle("checkResult", "参考站点连通"))
                return 178;
            const auto originalLink = test.healthLink;
            test.healthLink = "changed-network";
            test.linkPoll.start();
            if (!settle("checkResult", "线路已变化") || !settle("serviceResult6", "—"))
                return 179;
            test.healthLink = originalLink;
            for (auto id : {"nav-settings", "nav-logs", "settingsSections", "theme", "languageChoice", "startup",
                            "connectOnLogin", "resumeOnCrash", "closeBehavior", "autoLight", "quit",
                            "settings-connections", "port", "ruleEditor", "landingEditor", "runtimeDNS",
                            "networkTools", "trafficPanel", "modeUser", "modeService", "allowDirectFallback",
                            "developerOptions", "authorInfo", "releaseNetworkGuard"})
                if (!widget(id))
                    return 16;
            if (widget("nav-connections") || widget("coreChoice") || widget("coreCheck") || widget("logView") ||
                widget("releaseNetworkGuard")->isEnabled() || !widget("installService")->isHidden() ||
                !widget("startService")->isHidden() || test.chosenCore().isConcord())
                return 14;
            for (int i = 0; i < 6; ++i) {
                const auto id = "section-" + QByteArray::number(i);
                press(id.constData());
                if (test.settingsSection != i)
                    return 32;
            }
            press("section-0");
            press("settings-connections");
            if (test.page != Window::Connections || !widget("backSettings"))
                return 24;
            press("backSettings");
            press("nav-logs");
            if (test.page != Window::Logs || !widget("logView") || widget("logThreshold") ||
                widget("exportDiagnostics") || widget("backSettings"))
                return 25;
            press("nav-settings");
            press("runtimeDNS");
            auto* port = test.content->findChild<QSpinBox*>("port");
            port->setValue(test.port + 1);
            press("developerOptions");
            if (!widget("coreCheck") || !test.networkDraft || !test.networkDraft->dns ||
                test.content->findChild<QSpinBox*>("port")->value() != test.port + 1)
                return 26;
            auto* coreChoice = widget("coreChoice");
            if (!coreChoice || coreChoice->findChildren<QPushButton*>().size() != 2)
                return 35;
            coreChoice->findChildren<QPushButton*>().at(1)->click();
            if (!test.chosenCore().isConcord() || !test.coreName().startsWith("Concord ") || widget("coreCheck"))
                return 36;
            // Both editors share one saved policy, but have independent drafts.
            test.content->findChild<QLineEdit*>("ruleValue")->setText("example.org");
            press("landingAdd");
            test.content->findChild<QLineEdit*>("landingServer")->setText("127.0.0.1");
            test.content->findChild<QLineEdit*>("landingPort")->setText("11080");
            test.landingPanel->findChild<QPushButton*>("policySave")->click();
            QApplication::processEvents();
            if (test.policy.at("landings").size() != 1 || !test.policy.at("rules").empty() ||
                test.content->findChild<QLineEdit*>("ruleValue")->text() != "example.org")
                return 33;
            test.rulePanel->findChild<QPushButton*>("policySave")->click();
            QApplication::processEvents();
            if (test.policy.at("landings").size() != 1 || test.policy.at("rules").size() != 1 ||
                !test.networkDraft || !test.portDraft)
                return 34;
            press("undoNetwork");
            test.content->findChild<QSpinBox*>("port")->setValue(test.port);
            if (test.hasEdits())
                return 27;
            press("nav-logs");
            if (!widget("logThreshold") || !widget("exportDiagnostics"))
                return 28;
            press("nav-settings");
            press("developerOptions");
            if (widget("coreChoice") || test.chosenCore().isConcord() || !test.coreName().startsWith("Mihomo "))
                return 37;
            using Choice = ui::ConnectionChoice;
            using Service = ml::serviceMode::State;
            auto decide = [&](Service status, bool locked, const char* button, Choice expected) {
                bool valid = false;
                QTimer::singleShot(0, &test, [&] {
                    auto* box = test.findChild<QDialog*>("connectionChoice");
                    if (!box)
                        return;
                    auto* user = box->findChild<QPushButton*>("connectUser");
                    valid = bool(user) != locked && (locked || user->accessibleDescription().contains("公网 IP"));
                    if (auto* action = box->findChild<QPushButton*>(button))
                        action->click();
                    else
                        box->reject();
                });
                return ui::connectionChoice(&test, status, true, locked, false) == expected && valid;
            };
            if (!decide(Service::Missing, false, "connectUser", Choice::User) ||
                !decide(Service::Missing, false, "connectService", Choice::Service) ||
                !decide(Service::Off, false, "cancel", Choice::Cancel) ||
                !decide(Service::Ready, false, "connectService", Choice::Service) ||
                !decide(Service::Outdated, false, "connectService", Choice::Manage) ||
                !decide(Service::Off, true, "connectUser", Choice::Cancel))
                return 38;
            auto legacy = test.runtime.serialize();
            legacy["singBox"] = true;
            legacy["allowDirectFallback"] = true;
            auto old = ml::RuntimeOptions::from(legacy);
            if (old.serialize().contains("singBox") || !old.allowDirectFallback || !test.storeRuntime(old) ||
                test.effectiveMode() != "rule")
                return 15;
            test.render(Window::Settings);
            press("allowDirectFallback");
            if (test.runtime.allowDirectFallback || test.effectiveMode() != "global" || test.mode != "rule")
                return 29;
            test.recordGuard(std::nullopt);
            if (test.guardPending)
                return 35;
            test.recordGuard(std::nullopt, true);
            if (!test.guardPending || test.guardConfirmed)
                return 36;
            test.recordGuard(true);
            test.render(Window::Settings);
            press("allowDirectFallback");
            if (!test.guardConfirmed || test.runtime.allowDirectFallback ||
                test.content->findChild<QPushButton*>("allowDirectFallback")->isChecked())
                return 37;
            test.recordGuard(false);
            if (test.guardPending || test.guardConfirmed)
                return 38;
            const auto config = account::importText("anytls://demo-only@127.0.0.1:8443/#Local");
            if (config.files.count != 1 || config.files.singbox.empty())
                return 3;
            ml::Engine().check(config.files.yaml);
            if (!ml::serviceMode::helperVerified())
                return 7;
            if (ml::RuntimeOptions::from(nlohmann::json::object()).allowDirectFallback ||
                !test.findChild<QWidget*>("allowDirectFallback"))
                return 17;
            ml::Engine protectedCore;
            protectedCore.start(config.files.yaml, 10090, "rule", true, {}, {}, true, {}, false, {}, {}, {}, true,
                                {}, true); // Validate service policy and kernel configuration only.
            QTemporaryDir home;
            if (!home.isValid())
                return 39;
            if (!ml::checks::executableNames())
                return 44;
            if (!ml::checks::updateStore(home.filePath("更新"), config.files.yaml))
                return 45;
            if (!ml::checks::udpConflict(home.path().toStdWString(), config.files.yaml))
                return 46;
            if (const auto error = WindowsRegressionChecks::run(home, config))
                return error;
            ml::Engine alternate;
            alternate.setTestCoreHome(home.path().toStdWString());
            alternate.setCore(ml::CoreImage::concord());
            alternate.start(config.files.yaml, 0, "rule", true, {}, {}, true, {}, false, {}, {}, {}, true, {}, true);
            alternate.start(config.files.yaml, 0);
            if (!alternate.running() || alternate.nodes().empty() ||
                QDirIterator(home.path(), {"config.yaml"}, QDir::Files, QDirIterator::Subdirectories).hasNext())
                return 40;
            alternate.select(alternate.nodes().front());
            alternate.setMode("global");
            alternate.setMode("rule");
            alternate.stats();
            alternate.stop();
            // Exercise the actual overview button against a private loopback
            // listener. No settings, system proxy or Windows service are touched.
            {
                Window first(test.network);
                first.setAttribute(Qt::WA_DontShowOnScreen);
                first.pulse.stop();
                first.engine.setTestCoreHome(home.path().toStdWString());
                first.port = 0;
                first.route = "local";
                first.data = config;
                first.indexNodes();
                first.autoOn = false;
                first.render(Window::Home);
                first.show();
                auto clickPower = [&](QString button = {}) {
                    auto* power = first.content->findChild<QPushButton*>("power");
                    if (!power || !power->isEnabled())
                        return false;
                    bool prompted = false;
                    QTimer choice;
                    choice.setSingleShot(true);
                    QObject::connect(&choice, &QTimer::timeout, &first, [&] {
                        if (auto* box = first.findChild<QDialog*>("connectionChoice")) {
                            prompted = true;
                            if (auto* action = box->findChild<QPushButton*>(button))
                                action->click();
                            else
                                box->reject();
                        }
                    });
                    choice.start(0);
                    power->click();
                    first.workers.waitForDone();
                    QApplication::processEvents();
                    return prompted == !button.isEmpty() && first.page == Window::Home && !first.busy;
                };
                if (!clickPower("cancel") || first.connected() || first.runtime.allowDirectFallback)
                    return 41;
                if (!clickPower("connectUser") || !first.connected() || !first.runtime.allowDirectFallback ||
                    !first.engine.running() || ml::serviceMode::enabled())
                    return 42;
                const auto report = first.diagnostics();
                if (first.engine.udpEndpoints().ipv4 < 1 || !report.contains(" / mihomo.exe") ||
                    !report.contains("Core UDP endpoints") || report.contains("127.0.0.1") ||
                    report.contains("demo-only"))
                    return 47;
                if (!clickPower() || first.connected() || !clickPower() || !first.connected() || !clickPower())
                    return 43;
                if (!first.diagnostics().contains("IPv4 n/a / IPv6 n/a"))
                    return 48;
            }
            // Exercise metadata refresh without requesting a profile or contacting the provider.
            int calls = 0;
            auto usage = account::usage(L"https://example.org/", "session-test", [&](const account::Request& req) {
                ++calls;
                if (req.url.find(L"/appsync?") == std::wstring::npos ||
                    req.headers.find(L"X-Device-") != std::wstring::npos ||
                    req.body.find("connected") != std::string::npos)
                    throw std::runtime_error("unexpected account request");
                return R"({"data":{"days":0,"expired_at":1950000000,"tfPercentage":75,"useTf":"5 GB","transfer_enable":"20 GB","token":"test-rotated"}})";
            });
            if (calls != 1 || usage.resetDays != L"0" || !usage.usageAt || usage.token != "test-rotated" ||
                usage.quotaUsed != L"5 GB" || usage.files.count)
                return 18;
            test.data = usage;
            test.accountSource = true;
            test.render(Window::Profile);
            auto plan = test.content->findChild<QWidget*>("accountPlan");
            auto details = test.content->findChild<QWidget*>("accountDetails");
            if (!plan || !details || !details->isHidden() || plan->isHidden() || !plan->findChild<QWidget*>("quota"))
                return 19;
            test.updated = 1700000000000LL;
            test.base = "https://example.org/";
            test.network = [](const account::Request&) -> std::string {
                return R"({"data":{"days":2,"useTf":"6 GB","token":"session-next"}})";
            };
            test.refreshUsage(true);
            test.workers.waitForDone();
            QApplication::processEvents();
            if (test.usagePending || test.data.token != "session-next" || test.data.quotaUsed != L"6 GB" ||
                test.updated != 1700000000000LL || test.data.quotaTotal != L"20 GB")
                return 21;
            test.data = config;
            test.accountSource = false;
            test.indexNodes();
            test.render(Window::Home);
            press("editHome");
            auto* editor = test.findChild<QCheckBox*>("homeOption2");
            if (!editor || !editor->isChecked())
                return 175;
            editor->setChecked(false);
            auto* chartOption = editor->window()->findChild<QCheckBox*>("homeOption4");
            if (!chartOption || chartOption->isChecked() || chartOption->isEnabled())
                return 180;
            editor->window()->findChild<QPushButton*>("homeSave")->click();
            QApplication::processEvents();
            if ((test.homeModules & (Window::HomeStats | Window::HomeChart)) || !widget("homeStatistics") ||
                !widget("homeStatistics")->isHidden())
                return 176;
            test.homeModules = Window::DefaultHome;
            for (bool enabled : {false, true}) {
                test.terminalEnabled = enabled;
                test.render(Window::Home);
                if (!widget("connectionHint") || bool(test.content->findChild<QWidget*>("overviewPort")) != enabled ||
                    bool(test.content->findChild<QWidget*>("overviewCopy")) != enabled)
                    return 20;
            }
            test.connectedAt = QDateTime::currentMSecsSinceEpoch();
            test.liveNode = test.names.first();
            test.measuredNode = test.liveNode;
            test.measuredMs = 42;
            test.render(Window::Home);
            if (!test.overviewDelay || test.overviewDelay->text() != "42 ms")
                return 22;
            test.measuredNode = "old";
            test.metrics();
            if (test.overviewDelay->text() == "42 ms")
                return 23;
            test.remaining = 1;
            test.probeOverview();
            if (test.overviewProbing)
                return 49;
            test.remaining = 0;
            test.connectedAt = 0;
            test.data = account::importText("anytls://demo-only@127.0.0.1:8443/#HK01\n"
                                            "anytls://demo-only@127.0.0.1:8444/#JP01");
            test.data.routing = mx::Json::parse(R"({"proxy-groups":[
                {"name":"Main","type":"select","proxies":["HK01","Auto","JP01"]},
                {"name":"Auto","type":"url-test","proxies":["HK01","JP01"]}]})");
            test.terms = {"HK01"};
            test.groupName = "Main";
            test.autoOn = true;
            test.indexNodes();
            auto automatic = test.urlTest("Auto");
            if (!automatic || test.autoOn || test.selected() != "Auto" || !test.displayed().contains("HK01") ||
                automatic->nodes != std::vector<std::string>{"JP01"})
                return 30;
            test.render(Window::Nodes);
            if (test.content->findChild<QPushButton*>("smart"))
                return 31;
            return 0;
        } catch (...) {
            return 4;
        }
    }
    const bool login = app.arguments().size() == 2 && app.arguments().at(1) == ml::startup::autostartArgument;
    auto lock = CreateMutexW(nullptr, FALSE, L"Local\\MaoLink.Desktop.Cpp.2");
    if (!lock || GetLastError() == ERROR_ALREADY_EXISTS) {
        if (!login) {
            if (auto hwnd = FindWindowW(nullptr, L"MaoLink")) {
                DWORD_PTR handled = 0;
                // Ask the existing instance to restore its Qt page, including lightweight mode.
                if (!SendMessageTimeoutW(hwnd, Window::activationMessage(), 0, 0, SMTO_ABORTIFHUNG, 1500,
                                         &handled) ||
                    !handled)
                    ShowWindowAsync(hwnd, SW_RESTORE); // older versions
                SetForegroundWindow(hwnd);
            }
        }
        if (lock)
            CloseHandle(lock);
        return 0;
    }
    ui::style();
#ifdef MAOLINK_STANDALONE
    QString error;
    if (!prepareComponents(&error)) {
        if (!login)
            QMessageBox::critical(nullptr, "MaoLink", error);
        CloseHandle(lock);
        return 1;
    }
#endif
    int status = 1;
    try {
        ml::serviceMode::load();
        Window window({}, login);
        window.openAtStartup();
        status = app.exec();
        if (window.wantsRelaunch())
            status = 42;
    } catch (...) {
        if (!login)
            QMessageBox::critical(nullptr, "MaoLink", "启动失败，请检查本机目录权限和解压的程序文件。");
    }
    CloseHandle(lock);
    if (status == 42)
        return QProcess::startDetached(QCoreApplication::applicationFilePath(), QStringList{}) ? 0 : 1;
    return status;
}
