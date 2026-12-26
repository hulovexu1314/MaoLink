#pragma once
#include "window.hpp"
#include "services.hpp"
#include "plan_usage.hpp"
#include "subscription_merge.hpp"
#include "subscription_store.hpp"
#include "node_health.hpp"
#include "policy_regression.hpp"
#include <QSemaphore>
#include <windows.h>
#include <atomic>

// Exercise the same handlers as the UI. A fake transport disables system changes,
// and the temporary directory contains both DPAPI fixtures and loopback cores.
struct WindowsRegressionChecks {
    using Json = mx::Json;
#include "guard_regression.hpp"
#include "subscription_regression.hpp"
#include "transaction_regression.hpp"
#include "health_regression.hpp"
    static int run(const QTemporaryDir& home, const account::Result& sample) {
        if (!ml::servicePolicyRegression())
            return 146;
        std::atomic<int> requests = 0;
        account::Transport offline = [&](const account::Request&) -> std::string {
            ++requests;
            throw std::runtime_error("offline");
        };
        auto init = [&](Window& w) {
            w.setAttribute(Qt::WA_DontShowOnScreen);
            w.pulse.stop();
            w.port = 0;
            w.engine.setTestCoreHome(home.path().toStdWString());
            w.data = sample;
            w.base = "https://test.invalid/";
            w.email = "first@test.invalid";
            w.data.token = "fixture-session";
            w.accountSource = true;
            w.route = "local";
            w.autoOn = false;
            w.indexNodes();
        };
        auto drain = [](Window& w) {
            // The preflight completion can enqueue a second task for warm-up.
            for (int i = 0; i < 8; ++i) {
                w.workers.waitForDone();
                QApplication::processEvents();
                if (!w.busy)
                    return true;
            }
            return false;
        };
        // R01. Drop real loopback confirmations at the controller boundary.
        // A transient failure must converge, uncertainty must end the session.
        {
            int lost = 0, reads = 0;
            std::string observed;
            Window w(offline);
            init(w);
            w.testProfilePath = home.filePath("mode.dpapi");
            w.runtime.allowDirectFallback = true;
            w.mode = "global";
            w.engine.setTestCoreHome(home.path().toStdWString(), [&](const std::string& actual) {
                observed = actual;
                ++reads;
                if (lost > 0) {
                    --lost;
                    throw std::runtime_error("simulated lost confirmation");
                }
            });
            w.launch(true);
            if (!drain(w) || !w.connected() || !w.engine.running())
                return 80;
            try {
                w.engine.setMode("invalid");
                return 81;
            } catch (const std::runtime_error&) {
                if (!w.engine.running() || reads != 0)
                    return 82;
            }
            lost = 1;
            w.selectMode("direct");
            if (!drain(w) || !w.connected() || w.effectiveMode() != "direct" || observed != "direct" || reads != 2)
                return 83;
            w.selectMode("global");
            if (!drain(w) || !w.connected() || w.effectiveMode() != "global" || observed != "global" || reads != 3)
                return 84;
            lost = 2;
            w.selectMode("direct");
            if (!drain(w) || observed != "direct" || reads != 5 || w.connected() || w.engine.running() ||
                w.running || w.information.isEmpty() || local::read(w.testProfilePath).at("mode") != "global")
                return 85;
            w.launch(true);
            if (!drain(w) || !w.connected() || w.effectiveMode() != "global")
                return 86;
            w.disconnectCore();
            if (!drain(w))
                return 87;
        }
        // W1. Cover a cold start and a direct-mode listener left by the previous setting.
        {
            Window w(offline);
            init(w);
            w.terminalEnabled = true;
            w.mode = "direct";
            w.launchTerminal(w.terminalShell);
            if (!drain(w) || w.engine.running() || w.terminalProxyReady())
                return 50;
            w.runtime.allowDirectFallback = true;
            w.launchTerminal(w.terminalShell);
            if (!drain(w) || !w.engine.running() || !w.terminalProxyReady())
                return 51;
            w.render(Window::Settings);
            auto* fallback = w.content->findChild<QPushButton*>("allowDirectFallback");
            if (!fallback)
                return 52;
            fallback->click();
            if (!drain(w) || w.runtime.allowDirectFallback || w.engine.running() || w.terminalProxyReady())
                return 53;
            w.launchTerminal(w.terminalShell);
            if (!drain(w) || w.engine.running())
                return 54;
        }
        // W2. Both startup checks use this predicate. Never touch WinINet or WFP.
        {
            using Start = local::ProxyStart;
            using Proxy = local::ProxySnapshot;
            const Proxy direct{1, {}}, manual{3, L"127.0.0.1:1234"}, pac{5, {}};
            auto refused = [](Start start, const Proxy& current, std::optional<Proxy> expected) {
                try {
                    local::validateProxyStart(start, current, expected);
                    return false;
                } catch (const local::ProxyConflict&) {
                    return true;
                }
            };
            if (!refused(Start::Login, manual, manual) || !refused(Start::Login, pac, pac) ||
                !refused(Start::Login, direct, {}) || !refused(Start::Login, direct, manual) ||
                !refused(Start::Recovery, manual, direct) || refused(Start::Login, direct, direct) ||
                refused(Start::Manual, manual, {}))
                return 55;
            Window w(offline);
            init(w);
            const auto group = w.groupName.toStdString();
            auto checkPin = [&](const std::string& name) {
                w.engine.start(sample.files.yaml, 0, "rule", false, {}, group, true, {}, false,
                               {}, {}, {}, true, {}, true, name, "Selector");
            };
            checkPin("Local");
            try {
                checkPin("Removed");
                return 56;
            } catch (const std::runtime_error&) {
            }
        }
        // W3. Lock the file only during load. Later saves must still preserve every byte.
        {
            const auto path = home.filePath("profile.dpapi");
            Window source(offline);
            init(source);
            source.testProfilePath = path;
            if (!source.loadProfile() || !source.save())
                return 57;
            auto bytes = [&] {
                QFile file(path);
                return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
            };
            const auto original = bytes();
            Window w(offline);
            w.pulse.stop();
            w.testProfilePath = path;
            HANDLE lock = CreateFileW(QDir::toNativeSeparators(path).toStdWString().c_str(), GENERIC_READ,
                                      0, nullptr, OPEN_EXISTING, 0, nullptr);
            if (lock == INVALID_HANDLE_VALUE)
                return 58;
            const bool loaded = w.loadProfile();
            CloseHandle(lock);
            if (loaded || !w.profileBlocked || original.isEmpty())
                return 59;
            w.closeBehavior = "minimize";
            auto changed = w.policy;
            changed["rulesEnabled"] = true;
            w.savePolicy(changed, false);
            w.logout();
            w.importData("anytls://fixture@127.0.0.1:8444/#Replacement", {}, "Replacement");
            if (w.busy || w.ready() || w.save() || bytes() != original || w.policy == changed)
                return 60;
            w.render(Window::Import);
            auto* retry = w.content->findChild<QPushButton*>("retryProfile");
            if (!retry)
                return 61;
            retry->click();
            if (w.profileBlocked || w.data.token != source.data.token || w.data.files.yaml != sample.files.yaml ||
                w.engine.running() || !w.save())
                return 62;
            auto invalid = source.profileState();
            invalid["activeSubscription"] = "invalid";
            local::write(path, invalid);
            Window broken(offline);
            broken.pulse.stop();
            broken.testProfilePath = path;
            if (broken.loadProfile() || broken.ready() || broken.loggedIn() || broken.save() ||
                local::read(path) != invalid)
                return 63;
            invalid = source.profileState();
            invalid["subscriptions"] = Json::array({{{"name", "Missing snapshot"}}});
            local::write(path, invalid);
            if (broken.loadProfile() || broken.save() || local::read(path) != invalid)
                return 78;
            if (!QFile::rename(path, path + ".bak") || broken.loadProfile() || broken.save() || QFile::exists(path))
                return 64;
        }
        // W4. Replacement is transactional even when the account server rotated the token.
        {
            Window w(offline);
            init(w);
            w.testProfilePath = home.filePath("sync.dpapi");
            w.choice = "Local";
            w.explicitChoice = true;
            if (!w.save())
                return 65;
            auto candidate = [](bool invalid) {
                auto result = account::sync(L"https://test.invalid/", "fixture-session",
                    [invalid](const account::Request& req) -> std::string {
                        if (req.url.find(L"/appsync?") != std::wstring::npos)
                            return R"({"data":{"token":"rotated-token"}})";
                        if (invalid)
                            return R"({"data":{"profile":{"proxies":[{"name":"New","type":"http","server":"127.0.0.1","port":8090}],"proxy-providers":{"unused":{"type":"http"}}}}})";
                        return R"({"data":{"profile":{"proxies":[{"name":"Local","type":"http","server":"127.0.0.1","port":8090}]}}})";
                    });
                result.usageAt = 1234567;
                result.used = L"2 GB";
                return result;
            };
            auto bad = candidate(true);
            if (!bad.files.count || !bad.routing.contains("routing-error"))
                return 66;
            w.accept(std::move(bad), true);
            if (!drain(w))
                return 67;
            const auto saved = local::read(w.testProfilePath);
            if (saved.at("yaml") != sample.files.yaml || saved.at("token") != "rotated-token" ||
                saved.at("used") != "2 GB" || saved.at("choice") != "Local" ||
                w.data.files.yaml != sample.files.yaml || !w.explicitChoice || !w.routingError.isEmpty())
                return 68;
            auto other = candidate(true);
            other.token = "other-session";
            w.accept(std::move(other), true, {}, "https://other.invalid/", "other@test.invalid");
            if (!drain(w) || w.email != "first@test.invalid" || local::read(w.testProfilePath) != saved)
                return 69;
            auto next = candidate(false);
            const auto yaml = next.files.yaml;
            w.accept(std::move(next), true);
            if (!drain(w) || yaml.empty() || yaml == sample.files.yaml || w.data.files.yaml != yaml ||
                local::read(w.testProfilePath).at("yaml") != yaml)
                return 70;
        }
        // W5. Never silently pin or start a replacement when the previous member is gone.
        {
            Window w(offline);
            init(w);
            w.data = account::importText("anytls://fixture@127.0.0.1:8444/#New");
            w.data.routing = Json::parse(R"({"proxy-groups":[{"name":"Main","type":"select","proxies":["New"]}]})");
            w.groupName = "Main";
            w.choice = "Local";
            w.explicitChoice = true;
            w.lastConnection = w.interrupted = w.connectionSnapshot("Selector", false);
            w.indexNodes();
            if (!w.choice.isEmpty() || w.explicitChoice || !w.selectionExpired || !w.lastConnection.empty() ||
                !w.interrupted.empty() || w.displayed() != QStringList{"New"})
                return 71;
            w.indexNodes();
            const auto saved = w.profileState();
            w.restoreProfile(saved);
            w.launch(false);
            if (!w.selectionExpired || !drain(w) || w.engine.running())
                return 72;
            w.selectNode("New");
            if (w.selectionExpired || w.choice != "New" || !w.explicitChoice)
                return 77;
        }
        // W6. A missing service pauses recovery, without direct sync or guard removal.
        for (const bool confirmed : {true, false}) {
            Window w(offline);
            init(w);
            w.resumeOnCrash = true;
            w.guardPending = true;
            w.guardConfirmed = confirmed;
            w.choice = "Local";
            w.explicitChoice = true;
            w.interrupted = w.connectionSnapshot("Selector", false);
            const int before = requests;
            w.beginStartup(true);
            if (!drain(w) || requests != before || !w.guardPending || w.guardConfirmed != confirmed ||
                w.engine.running() || w.information.isEmpty())
                return 73;
        }
        // W7. Exercise the actual request decoder using deterministic service replies.
        {
            int replies = 0;
            auto action = [&](const char* op, const char* reply) {
                return account::service(L"https://test.invalid/", "fixture-session", op,
                    {{"trade_no","TEST-123"}, {"code","test"}, {"plan_id","1"}, {"period","fixture"}},
                    [&](const account::Request&) -> std::string { ++replies; return reply; });
            };
            auto rejected = [&](const char* op, const char* reply) {
                const int before = replies;
                try {
                    action(op, reply);
                    return false;
                } catch (const std::runtime_error&) {
                    return replies == before + 1;
                }
            };
            for (auto op : {"cancel", "coupon", "save"}) {
                if (!rejected(op, R"({"status":"error","message":"failed"})") ||
                    !rejected(op, R"({"status":"unknown","data":true})"))
                    return 74;
                if (std::string(op) != "save")
                    action(op, R"({"status":1,"data":true})");
            }
            if (!rejected("coupon", R"({"status":1,"data":{"status":"error"}})") ||
                !rejected("save", R"({"status":1,"data":1})") ||
                !rejected("save", R"({"status":"success","data":{}})") ||
                !rejected("save", R"({"trade_no":"TEST-ABC","data":{"trade_no":"TEST-123"}})"))
                return 75;
            for (auto reply : {R"({"status":"success","data":{"trade_no":"TEST-123"}})",
                               R"({"trade_no":"TEST-123"})", R"({"data":"TEST-123"})"})
                if (account::createdOrderNumber(action("save", reply)) != "TEST-123")
                    return 76;
        }
        try {
            guardRegression();
        } catch (const std::exception& e) {
            qWarning("Guard regression: %s", e.what());
            return 90;
        }
        try {
            subscriptionRegression();
        } catch (const std::exception& e) {
            qWarning("Subscription regression: %s", e.what());
            return 88;
        }
        try {
            healthRegression(home);
        } catch (const std::exception& e) {
            qWarning("Health regression: %s", e.what());
            return 94;
        }
        try {
            transactionRegression();
        } catch (const std::exception& e) {
            qWarning("Transaction regression: %s", e.what());
            return 89;
        }
        return 0;
    }
};
