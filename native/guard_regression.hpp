// Included inside WindowsRegressionChecks. All windows use a fake account
// transport. Core launches use the private loopback harness and no service.
static void guardRegression() {
    QTemporaryDir home;
    if (!home.isValid())
        throw std::runtime_error("guard regression: missing temporary directory");
    std::atomic<int> requests = 0;
    account::Transport offline = [&](const account::Request& request) -> std::string {
        ++requests;
        if (request.url.find(L"/appsync?") != std::wstring::npos)
            return R"({"data":{"useTf":"6 GB","token":"session-updated"}})";
        return R"({"data":{"profile":"anytls://fixture@127.0.0.1:8444/#Local"}})";
    };
    auto init = [&](Window& w) {
        w.setAttribute(Qt::WA_DontShowOnScreen);
        w.pulse.stop();
        w.engine.setTestCoreHome(home.path().toStdWString());
        w.port = 0;
        w.route = "local";
        w.data = account::importText("anytls://fixture@127.0.0.1:8444/#Local");
        w.data.token = "session-initial";
        w.base = "https://test.invalid/";
        w.email = "fixture@test.invalid";
        w.accountSource = true;
        w.indexNodes();
    };
    auto drain = [](Window& w) {
        for (int i = 0; i < 8; ++i) {
            w.workers.waitForDone();
            QApplication::processEvents();
            if (!w.busy && !w.usagePending)
                return;
        }
        throw std::runtime_error("guard regression: task did not finish");
    };
    const auto manual = Json::parse(
        R"({"proxy-groups":[{"name":"Main","type":"select","proxies":["DIRECT","Local"]}],"rules":["MATCH,Main"]})");
    // R02. Use the protected validation path. The fake broker only sees a
    // request when the final projected group passes the engine's preflight.
    {
        Window w(offline);
        init(w);
        int guardRequests = 0;
        auto preflight = [&](const std::set<std::string>& excluded, bool automatic) {
            w.engine.start(w.data.files.yaml, 0, "global", false, manual, "Main", true, excluded, false,
                           {}, {}, {}, true, {}, true, {}, "Selector", false, automatic);
            ++guardRequests;
        };
        bool rejected = false;
        try {
            preflight({"Local"}, true);
        } catch (const std::runtime_error& e) {
            rejected = QString::fromUtf8(e.what()).contains("没有符合优选条件的节点");
        }
        if (!rejected || guardRequests || w.engine.running())
            throw std::runtime_error("R02: empty client selection passed preflight");
        preflight({"Local"}, false);
        preflight({}, true);
        if (guardRequests != 2)
            throw std::runtime_error("R02: a valid selector was refused");
        // Also exercise the Window-to-engine option wiring for single-group mode.
        w.data.routing = manual;
        w.simple = w.autoOn = true;
        w.terms = {"Local"};
        w.indexNodes();
        w.launch(false);
        drain(w);
        if (w.running || !w.information.contains("没有符合优选条件的节点"))
            throw std::runtime_error("R02: simple mode dropped automatic exclusions");
    }
    // R02. A missing parent directory forces a real recovery-file write
    // failure. No path below opens WinINet or contacts the Windows service.
    {
        using Start = local::ProxyStart;
        auto check = [&](Start start, bool freshGuard, bool failBeforeWrite, bool expectedUndo) {
            int writes = 0, undos = 0;
            bool failed = false;
            try {
                local::takeOverProxy(start, freshGuard, [&] {
                    if (failBeforeWrite)
                        local::write(home.filePath("missing/system-proxy.dpapi"), Json::object());
                    return local::ProxySnapshot{3, L"127.0.0.1:10090"};
                }, [&](const local::ProxySnapshot&) {
                    ++writes;
                    throw std::runtime_error("proxy write result unknown");
                }, [&] { ++undos; });
            } catch (const std::runtime_error&) {
                failed = true;
            }
            if (!failed || writes != int(!failBeforeWrite) || undos != int(expectedUndo))
                throw std::runtime_error("R02: incorrect guard rollback at proxy write boundary");
        };
        for (const auto start : {Start::Login, Start::Recovery, Start::Manual}) {
            check(start, true, true, start != Start::Manual);
            check(start, false, true, false);
            check(start, true, false, false);
            check(start, false, false, false);
        }
    }
    // R03. Both login and crash recovery must be consumed even when the
    // service cannot be reached. An ordinary sync may only warm the listener.
    for (const bool login : {false, true}) {
        Window w(offline, login);
        init(w);
        w.resumeOnCrash = true;
        w.choice = "Local";
        w.explicitChoice = true;
        w.lastConnection = w.interrupted = w.connectionSnapshot("Selector", false);
        w.recordGuard(std::nullopt, true);
        w.loginRetry.start(60000);
        const int before = requests;
        w.beginStartup(true);
        drain(w);
        if (requests != before || !w.interrupted.empty() || w.loginRetry.isActive() ||
            w.guardWarningQueued != login || !w.guardPending || w.guardConfirmed)
            throw std::runtime_error("R03: paused startup retained a recovery request or lost its warning");
        w.interrupted = w.lastConnection;
        w.loginRetry.start(60000);
        w.disconnectCore();
        drain(w);
        if (!w.interrupted.empty() || w.loginRetry.isActive())
            throw std::runtime_error("R03: disconnect did not cancel recovery");
        w.recordGuard(false);
        if (w.guardWarningQueued)
            throw std::runtime_error("R02: notification outlived the guard");
        w.sync();
        drain(w);
        if (requests != before + 2 || w.data.token != "session-updated" || !w.engine.running() ||
            w.connected() || w.guardPending || !w.information.isEmpty())
            throw std::runtime_error("R03: a manual sync attempted to reconnect");
    }
    // R04. Exercise the setting and confirmation dialog with an unpinned
    // selector, then check that an explicit choice survives the same transition.
    {
        Window w(offline);
        init(w);
        w.data.routing = manual;
        w.mode = "global";
        w.indexNodes();
        w.launch(false);
        drain(w);
        if (!w.engine.running() || w.displayed() != QStringList{"Local"} || w.explicitChoice)
            throw std::runtime_error("R04: incorrect strict warm-up");
        w.render(Window::Settings);
        auto* fallback = w.content->findChild<QPushButton*>("allowDirectFallback");
        if (!fallback)
            throw std::runtime_error("R04: missing fallback control");
        QTimer::singleShot(0, &w, [&w] {
            if (auto* box = w.findChild<QMessageBox*>())
                box->button(QMessageBox::Ok)->click();
        });
        fallback->click();
        drain(w);
        if (w.running || !w.runtime.allowDirectFallback || w.displayed() != QStringList{"DIRECT", "Local"} ||
            w.selected() != "DIRECT")
            throw std::runtime_error("R04: stale fallback preview");
        const auto preview = w.selected();
        w.launch(true);
        drain(w);
        if (!w.connected() || w.engine.selected() != preview.toStdString())
            throw std::runtime_error("R04: preview differs from connected selector");
        w.disconnectCore();
        drain(w);
        w.selectNode("Local");
        w.runtime.allowDirectFallback = false;
        w.refreshRoutingChoices();
        w.runtime.allowDirectFallback = true;
        w.refreshRoutingChoices();
        if (!w.explicitChoice || w.selected() != "Local" || !w.displayed().contains("DIRECT"))
            throw std::runtime_error("R04: user pin was lost during policy change");
    }
    // R08. Show the account page so visibility and staleness checks pass.
    // After release the very next timer tick should refresh the old sample.
    for (const bool confirmed : {false, true}) {
        Window w(offline);
        init(w);
        w.recordGuard(confirmed ? std::optional<bool>(true) : std::nullopt, true);
        w.data.usageAt = 1;
        w.render(Window::Profile);
        w.show();
        const int before = requests;
        w.tick();
        drain(w);
        if (requests != before || w.data.usageAt != 1 || !w.content->findChild<QWidget*>("usageRefreshPaused"))
            throw std::runtime_error("R08: usage refreshed while protection was pending");
        w.recordGuard(false);
        w.render(Window::Profile);
        w.tick();
        drain(w);
        if (requests != before + 1)
            throw std::runtime_error("R08: automatic usage did not resume");
        if (w.data.token != "session-updated" || w.data.usageAt <= 1)
            throw std::runtime_error("R08: refreshed sample was not applied");
        if (w.content->findChild<QWidget*>("usageRefreshPaused"))
            throw std::runtime_error("R08: stale usage pause message");
    }
}
