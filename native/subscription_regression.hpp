// Included inside WindowsRegressionChecks to exercise Window's real save and update paths.
static void subscriptionRegression() {
    const auto check = [](bool ok, const char* reason) {
        if (!ok)
            throw std::runtime_error(reason);
    };
    QTemporaryDir home;
    check(home.isValid(), "subscriptions: temporary directory");
    const auto offline = [](const account::Request&) -> std::string { throw std::runtime_error("offline"); };
    auto init = [&](Window& w, const QString& file) {
        w.setAttribute(Qt::WA_DontShowOnScreen);
        w.pulse.stop();
        w.testProfilePath = home.filePath(file);
        w.engine.setTestCoreHome(home.path().toStdWString());
        w.port = 0;
        w.route = "local";
        w.quietLogin = true;
        w.connectOnLogin = false;
    };
    auto drain = [&](Window& w) {
        for (int i = 0; i < 8; ++i) {
            w.workers.waitForDone();
            QApplication::processEvents();
            if (!w.busy && !w.subscriptionRefreshPending) {
                w.workers.waitForDone(); // nonexclusive history writes
                QApplication::processEvents();
                return;
            }
        }
        throw std::runtime_error("subscriptions: unfinished work");
    };
    const auto profile = [](std::initializer_list<const char*> names, int port, bool unsupported) {
        Json doc = {{"proxies", Json::array()}};
        for (const auto* name : names)
            doc["proxies"].push_back({{"name", name}, {"type", "http"}, {"server", "127.0.0.1"}, {"port", port++}});
        if (unsupported)
            doc["proxy-providers"] = {{"unused", {{"type", "http"}}}};
        return account::sync(L"https://test.invalid/", "fixture-session",
            [&](const account::Request& request) -> std::string {
                if (request.url.find(L"/appsync?") != std::wstring::npos)
                    return R"({"data":{"token":"fixture-session"}})";
                return Json{{"data", {{"profile", doc}}}}.dump();
            });
    };
    const auto initial = profile({"Old"}, 8090, true);
    const auto changed = profile({"Old"}, 9089, true);
    const auto reordered = profile({"New", "Old"}, 9090, false);
    const auto removed = profile({"New"}, 9090, false);
    {
        // Manual subscription counters must not inherit account quotas, echo
        // unknown provider fields or wrap into an apparent unused allowance.
        const auto counters = ml::plan::parse("download=82; Upload=8; total=100;expire=1800000000;other=private");
        const ml::plan::Usage usage(counters,1799999900000LL);
        check(counters.size() == 4 && usage.used == 90 && usage.total == 100 &&
                  usage.expiry == 1800000000000LL && usage.warnings.size() == 2,
              "plan: provider usage, expiration and threshold");
        check(ml::plan::parse("upload=1; upload=0").empty() && ml::plan::parse("expire=-1").empty() &&
                  ml::plan::parse("total=18446744073709551616").empty() &&
                  ml::plan::Usage(ml::plan::parse("upload=9223372036854775807;download=1")).used == -1 &&
                  ml::plan::Usage(ml::plan::parse("total=30;upload=1")).used == -1,
              "plan: malformed or missing counters");
        const ml::plan::Usage forever(ml::plan::parse("upload=1073741824; Download = 9663676416; total=107374182400; expire= ;"));
        const ml::plan::Usage due(ml::plan::parse("download=09; upload=0; total=10; expire=1800604800000"),1800000000000LL);
        const ml::plan::Usage ambiguous(ml::plan::parse("upload=1; Upload=2; upload=3; download=9; total=10; expire=1800000000"),1800000000000LL);
        check(forever.used == 10737418240LL && forever.total == 107374182400LL && !forever.expiry &&
                  due.warnings == QStringList{"即将到期","流量不足"} && ambiguous.used == -1 &&
                  ambiguous.warnings == QStringList{"已到期"} && ml::plan::parse("total=10;" + QString(2048,'x')).empty(),
              "plan: real counters, empty/duplicate fields and millisecond expiry");
        ml::Subscription item;
        item.url = "https://test.invalid/fixture?token=must-not-appear";
        item.name = "Library test";
        item.usage = counters;
        auto copy = ml::Subscription::read(item.state(true));
        check(copy.usage == counters && copy.usageWarning() && copy.usageSummary().contains("剩余"),
              "plan: subscription round trip");
        ml::Subscription snapshot;
        snapshot.name = "Merged";
        snapshot.snapshot = true;
        snapshot.mergedFrom = {item.libraryId, ml::Subscription{}.libraryId};
        check(ml::Subscription::read(snapshot.state(true)).mergedFrom == snapshot.mergedFrom &&
                  ml::Subscription::read(snapshot.state(false)).libraryId == snapshot.libraryId,
              "library: persistent source references");
        const std::string a = "anytls://a@127.0.0.1:8211/#Same";
        const std::string b = "anytls://b@127.0.0.1:8212/#Same";
        auto source = account::importText(a);
        auto other = account::importText(b);
        ml::SnapshotBuilder builder;
        builder.add(Json::parse(source.files.yaml));
        builder.add(Json::parse(other.files.yaml));
        builder.add(Json::parse(source.files.yaml));
        const auto merged = builder.finish(true);
        const auto config = Json::parse(merged.yaml);
        check(merged.count == 2 && config.at("proxies").at(1).at("name") == "Same (2)" &&
                  config.at("proxy-groups").size() == 1 && config.at("rules").size() == 1 &&
                  builder.finish(false).yaml == merged.yaml,
              "library: duplicate and conflicting names, mobile parity");
        bool refused = false;
        try {
            auto invalid = Json::parse(source.files.yaml);
            invalid["proxies"][0]["port"] = 0;
            builder.add(invalid);
            builder.finish(false);
        } catch (...) { refused = true; }
        check(refused,"library: corrupt input must not produce a partial snapshot");
        item.choice = "Same";
        item.pinned = true;
        source.token = "fixture-session";
        source.original = {{"login",source.token}};
        item.capture(source);
        auto settings = ml::normalizePolicy({});
        settings["rulesEnabled"] = true;
        settings["services"] = {{"ai",{{"target","NODE:Same"},{"endpointId",std::string(64,'e')}}}};
        settings["rules"] = Json::array({{{"type","DOMAIN"},{"value","example.test"},{"enabled",true},{"target","REJECT"}}});
        settings["landings"] = Json::array({{{"password","landing-private"}}});
        ml::VersionStore store{home.filePath("private-versions")};
        const auto manual = store.save(item,settings,{"HK"},true);
        const auto saved = store.read(manual).dump();
        auto restored = store.load(manual);
        const auto projected = restored.entry.open();
        check(saved.find("landing-private") == std::string::npos && saved.find("must-not-appear") == std::string::npos &&
                  projected.token.empty() && projected.original.empty() && projected.files.yaml == source.files.yaml &&
                  restored.entry.url.isEmpty() && restored.entry.pinned && restored.entry.choice == "Same" &&
                  restored.excluded == QStringList{"HK"} && restored.rules.at("rules") == settings.at("rules") &&
                  restored.rules.at("services") == settings.at("services"),
              "library: allowlisted encrypted backup and preferences");
        auto legacy = item.state(false);
        for (const auto* key : {"libraryId","snapshot","usage"})
            legacy.erase(key);
        auto upgraded = ml::Subscription::read(legacy);
        check(!upgraded.libraryId.isEmpty() && upgraded.usageSummary().isEmpty() && upgraded.open().files.yaml == source.files.yaml &&
                  ml::Subscription::read(upgraded.state(false)).libraryId == upgraded.libraryId,
              "library: old source and persistent identity after upgrade");
        auto oldVersion = store.read(manual);
        oldVersion["custom"].erase("services");
        local::write(QDir(store.path).filePath(manual),oldVersion);
        check(!store.load(manual).rules.contains("services"),"library: old records must not clear services");
        QStringList keys;
        for (int k=0;k<5;++k)
            keys.prepend(store.save(item,settings,{},false));
        check(store.files() == (keys.mid(0,3) << manual) && store.load(manual).entry.count == 1,
              "library: keep latest 3 revisions plus manual");
        for (int k=0;k<9;++k)
            store.save(item,settings,{},true);
        refused = false;
        try { store.save(item,settings,{},true); } catch (...) { refused = true; }
        check(refused && store.files().size() == 13,"library: manual cap must leave all revisions intact");
        for (int k=0;k<13;++k) {
            item.libraryId = ml::Subscription{}.libraryId;
            keys.prepend(store.save(item,settings,{},false));
        }
        check(store.files().filter("-a-") == keys.mid(0,12) && store.files().filter("-m-").size() == 10,
              "library: global automatic cap, manual versions preserved");
        store.remove(manual);
        check(store.list().size() == 21,"library: explicit deletion");
    }
    {
        const std::string old = "anytls://a@127.0.0.1:8211/#A", fresh = "anytls://a@127.0.0.1:8212/#A";
        account::Response reply{old,L"upload=12;download=32;total=100;expire="};
        Window w([&](const account::Request&) { return reply; });
        init(w,"usage.dpapi");
        const ml::VersionStore store{w.testProfilePath + ".versions"};
        ml::Subscription source;
        source.name = "Usage";
        source.url = "https://test.invalid/nodes";
        auto seed = account::subscribe(source.url.toStdWString(), w.network);
        source.usage = seed.subscriptionUsage;
        check(w.applySubscription({source},0,seed,false,false),"plan: load");
        w.render(Window::Home);
        reply.subscriptionUserinfo = L"Upload=1073741824; download=9663676416; total=10737418240; expire=0;";
        w.updateSubscription(0,true);
        drain(w);
        const auto info = w.subscriptions.at(0).usage;
        check(ml::plan::Usage(info).used == 10737418240LL && w.subscriptions.at(0).usageWarning() &&
                  !w.subscriptions.at(0).failed && store.files().isEmpty(),
              "plan: quota-only refresh should not create a version");
        reply = {"not a valid subscription",L"upload=0; download=0; total=100"};
        w.updateSubscription(0,true);
        drain(w);
        check(w.data.files.yaml == seed.files.yaml && w.subscriptions.at(0).failed && w.subscriptions.at(0).usage == info &&
                  store.files().isEmpty(),"plan: invalid update must preserve both configuration and counters");
        Window reopened(offline);
        init(reopened,"usage.dpapi");
        check(reopened.loadProfile() && reopened.subscriptions.at(0).usage == info,"plan: reload after failed update");
        reply = {fresh,L""};
        w.updateSubscription(0,true);
        drain(w);
        check(!w.subscriptions.at(0).failed && w.subscriptions.at(0).usageSummary().isEmpty() &&
                  w.data.files.yaml != seed.files.yaml && store.files().size() == 1 &&
                  store.load(store.files().first()).entry.open().files.yaml == seed.files.yaml,
              "plan: successful update without a header must clear stale quota and archive the previous profile");
    }
    {
        // Exercise the actual dialog, validator, encrypted save and refresh handlers.
        Window w(offline);
        init(w,"merged.dpapi");
        const ml::VersionStore store{w.testProfilePath + ".versions"};
        ml::Subscription a,b;
        a.name = "A";
        b.name = "B";
        b.capture(account::importText("anytls://b@127.0.0.1:8222/#Same"));
        check(w.applySubscription({a,b},0,account::importText("anytls://a@127.0.0.1:8221/#Same"),false,false),
              "merge: sources");
        w.render(Window::Profile);
        auto click = [&](const QString& name) {
            auto* button = w.content->findChild<QPushButton*>(name);
            check(button && button->isEnabled(),"merge: missing action");
            button->click();
            drain(w);
        };
        QTimer::singleShot(0,&w,[&w] {
            if (auto* dialog = w.findChild<QDialog*>()) {
                auto* list = dialog->findChild<QListWidget*>("mergeSourceList");
                auto* ok = dialog->findChild<QPushButton*>("createMergedSnapshot");
                if (list && list->count() == 2 && ok) {
                    list->item(0)->setCheckState(Qt::Checked);
                    list->item(1)->setCheckState(Qt::Checked);
                    ok->click();
                }
                if (dialog->isVisible()) dialog->reject();
            }
        });
        click("mergeSubscriptions");
        check(w.subscriptions.size() == 3 && w.activeSubscription == 0 && w.subscriptions.at(2).count == 2 &&
                  w.subscriptions.at(2).mergedFrom == QStringList{a.libraryId,b.libraryId},"merge: create with links");
        const auto first = w.subscriptions.at(2).archive;
        auto refresh = [&] {
            QTimer::singleShot(0,&w,[&w] {
                if (auto* box = w.findChild<QMessageBox*>())
                    box->button(QMessageBox::Ok)->click();
            });
            click("refreshMerge2");
        };
        refresh();
        check(w.subscriptions.at(2).archive == first && store.files().isEmpty(),"merge: unchanged version");
        auto& target = w.subscriptions[2];
        target.choice = "Same (2)";
        target.pinned = true;
        w.subscriptions[1].capture(account::importText("anytls://b@127.0.0.1:8223/#Same"));
        refresh();
        check(w.subscriptions.at(2).archive == first && store.files().isEmpty(),"merge: changed pin must block update");
        w.subscriptions[2].pinned = false;
        refresh();
        const auto updated = w.subscriptions.at(2).archive;
        check(updated != first && store.files().size() == 1 &&
                  store.load(store.files().first()).entry.archive == first,"merge: implicit selection and previous version");
        w.subscriptions[1].libraryId = ml::Subscription{}.libraryId;
        refresh();
        check(w.subscriptions.at(2).archive == updated && store.files().size() == 1,"merge: removed source");
    }
    check(initial.routing.contains("routing-error") && changed.routing.contains("routing-error") &&
              initial.files.yaml != changed.files.yaml && reordered.routing.empty() && removed.routing.empty(),
          "subscriptions: account fixtures");
    auto seed = [&](Window& w, const QString& file) {
        init(w, file);
        w.base = "https://test.invalid/";
        w.email = "first@test.invalid";
        w.data = initial;
        w.accountSource = true;
        w.simple = true;
        w.choice = "Old";
        w.explicitChoice = true;
        w.indexNodes();
        check(w.save(), "subscriptions: initial profile");
    };

    // R05. The same account can update usable nodes in single-group mode.
    // Neither another login nor a manual subscription can grant that preference.
    {
        Window w(offline);
        seed(w, "mode.dpapi");
        w.accept(changed, true, {}, w.base, "other@test.invalid");
        drain(w);
        check(w.data.files.yaml == initial.files.yaml && w.email == "first@test.invalid",
              "R05: another account inherited single-group mode");
        w.accept(changed, true);
        drain(w);
        check(w.simple && w.data.files.yaml == changed.files.yaml && w.choice == "Old" && w.explicitChoice &&
                  local::read(w.testProfilePath).at("routing") == changed.routing,
              "R05: single-group account update");
        w.applySubscription({ml::Subscription{}}, 0, account::importText("anytls://a@127.0.0.1:8234/#A"), false, false);
        check(!w.simple && w.cachedAccount.simple, "R05: independent account preference");
        w.accept(initial, true);
        drain(w);
        check(w.accountSource && w.simple && w.data.files.yaml == initial.files.yaml && w.choice == "Old",
              "R05: cached single-group preference");
    }
    // R06. A plain list no longer needs an overlay override, but its pin still
    // matters. Check both a reordered list and a genuinely removed member.
    for (bool missing : {false, true}) {
        const QString file = missing ? "removed.dpapi" : "reordered.dpapi";
        Window w(offline);
        seed(w, file);
        if (missing)
            w.quietLogin = false; // Ordinary updates would warm the listener without the expiry check.
        w.accept(missing ? removed : reordered, true);
        drain(w);
        const auto verify = [&](const Window& current) {
            check(!current.simple && current.names.value(0) == "New" && current.selectionExpired == missing &&
                      current.explicitChoice == !missing &&
                      (missing ? current.choice.isEmpty() && !current.engine.running() : current.choice == "Old"),
                  "R06: pin after transition to plain list");
        };
        verify(w);
        Window restored(offline);
        init(restored, file);
        check(restored.loadProfile(), "R06: reload");
        verify(restored);
    }
    // R07. A bad metadata field must not erase a readable account archive.
    {
        Window w(offline);
        seed(w, "cache.dpapi");
        w.applySubscription({ml::Subscription{}}, 0, account::importText("anytls://a@127.0.0.1:8234/#A"), false, false);
        const auto good = local::read(w.testProfilePath);
        auto bad = good;
        bad.at("accountCache")["hours"] = "0";
        local::write(w.testProfilePath, bad);
        Window restored(offline);
        init(restored, "cache.dpapi");
        check(!restored.loadProfile() && restored.profileBlocked, "R07: bad account metadata accepted");
        restored.closeBehavior = "quit";
        check(!restored.save() && local::read(w.testProfilePath) == bad, "R07: damaged cache overwritten");
        local::write(w.testProfilePath, good);
        check(restored.loadProfile() && restored.cachedAccount.open(true).files.yaml == initial.files.yaml &&
                  restored.save() && local::read(w.testProfilePath).at("accountCache") == good.at("accountCache"),
              "R07: cache recovery");
    }
    // R10. Hold B's background response while switching A -> B -> A. Skip
    // warm-up so the saved change is the user's choice alone.
    {
        QSemaphore entered, reply;
        const std::string nodes = "anytls://a@127.0.0.1:8231/#Old\nanytls://b@127.0.0.1:8232/#New";
        Window w([&](const account::Request&) -> std::string {
            entered.release();
            if (!reply.tryAcquire(1, 10000))
                throw std::runtime_error("R10: fixture timeout");
            return nodes;
        });
        init(w, "background.dpapi");
        ml::Subscription a, b;
        a.name = "A";
        b.name = "B";
        b.url = "https://test.invalid/b";
        b.hours = 1;
        b.capture(account::importText(nodes));
        b.choice = "Old";
        b.pinned = true;
        w.applySubscription({a, b}, 0, account::importText("anytls://a@127.0.0.1:8234/#A"), false, false);
        const auto activate = [&](int index) {
            w.rememberSubscription();
            w.applySubscription(w.subscriptions, index, w.subscriptions.at(index).open(), false, false);
        };
        {
            QSemaphoreReleaser unblock(reply);
            w.updateSubscription(1, true);
            check(entered.tryAcquire(1, 5000), "R10: missing request");
            activate(1);
            w.selectNode("New");
            activate(0);
            check(local::read(w.testProfilePath).at("subscriptions").at(1).at("choice") == "New",
                  "R10: pin not saved");
        }
        drain(w);
        const auto saved = ml::Subscription::read(local::read(w.testProfilePath).at("subscriptions").at(1));
        check(saved.updated > 0 && !saved.failed && saved.pinned && saved.choice == "New" &&
                  w.subscriptions.at(1).choice == "New" && w.activeSubscription == 0,
              "R10: stale response overwrote the new pin");
    }
}
