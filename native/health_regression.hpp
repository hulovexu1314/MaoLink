// Local-only fixtures: no service, user files or real network probes.
static void healthRegression(const QTemporaryDir& home) {
    auto check = [](bool ok, const char* why) {
        if (!ok)
            throw std::runtime_error(why);
    };
    Json request = {{"now", 2000000}, {"current", "Fast"}, {"scope", {"Wi-Fi", true}},
                    {"endpoints", {{"Fast", "edge-a"}, {"Steady", "edge-b"}}},
                    {"round", {{"Fast", 45}, {"Steady", 80}}}, {"smart", true}};
    Json store = Json::object(), report;
    for (int i = 0; i < 5; ++i) {
        request["now"] = 2000000 + 60 * i;
        request["round"]["Fast"] = i == 1 || i == 2 ? -1 : 45;
        report = ml::health::update(store, request);
        store = report.at("history");
    }
    check(report.at("pick") == "Steady", "a flaky link outranked the stable one");
    check(report.at("nodes").at("Fast").at("uptime") == 60, "availability calculation");
    check(report.at("nodes").at("Steady").at("score") == 100, "healthy score");
    check(ml::health::update(store, request).at("history") == store, "duplicate sample counted");
    check(store.dump().find("edge-a") == std::string::npos, "endpoint in storage");
    request["round"] = Json::object();
    request["smart"] = false;
    request["scope"] = {"Wi-Fi", false};
    check(ml::health::update(store, request).at("nodes").empty(), "different measurement methods mixed");
    request["scope"] = {"Wi-Fi", true};
    request["endpoints"]["Fast"] = "other";
    check(ml::health::update(store, request).at("nodes").size() == 1, "replaced endpoint inherited history");
    request["now"] = 2000000 + 60 * 4 + ml::health::week;
    check(ml::health::update(store, request).at("history").at("records").empty(), "stale records survived");
    {
        // 300 endpoints at the five-minute cadence exceed the file budget.
        // Keep the newest sample AND all seven days, also after reloading.
        Json dense = {{"version", 1}, {"records", Json::object()}};
        const qint64 start = 2200000000LL, now = start + ml::health::week - 300;
        Json q = {{"now", now}, {"scope", "dense"}, {"endpoints", Json::object()}, {"round", Json::object()}};
        ml::health::Series samples;
        for (int i = 0; i < ml::health::week; i += 300)
            samples.push_back({start + i, 50 + i / 86400});
        const auto packed = ml::health::pack(samples);
        const auto prefix = ml::health::digest(q.at("scope").dump());
        for (int i = 0; i < 300; ++i) {
            const auto name = std::to_string(i);
            q["endpoints"][name] = "demo";
            const auto key = ml::health::digest(prefix + Json::array({name, "demo"}).dump());
            dense["records"][key] = packed;
        }
        const auto capped = ml::health::update(dense, q);
        const auto& stats = capped.at("nodes").at("0");
        check(stats.at("count").get<size_t>() * 300 <= ml::health::maxSamples, "history cap exceeded");
        check(stats.at("last") == now && stats.at("trend") == Json::array({50, 51, 52, 53, 54, 55, 56}),
              "history cap dropped complete days");
        check(ml::health::update(capped.at("history"), q) == capped, "stored and displayed history diverged");
    }
    const auto path = home.filePath("node-health-test.dpapi");
    local::write(path, store);
    check(local::read(path) == store, "DPAPI history round-trip");

    Window screen([](const account::Request&) -> std::string { throw std::runtime_error("offline"); });
    screen.pulse.stop();
    screen.data = account::importText("anytls://demo-only@127.0.0.1:8443/#Fast\n"
                                      "anytls://demo-only@127.0.0.1:8444/#Steady");
    screen.indexNodes();
    screen.render(Window::Nodes);
    check(screen.content->findChild<QComboBox*>("smartLevel") != nullptr, "missing smart level");
    const auto sort = screen.content->findChild<QComboBox*>("sort");
    check(sort && sort->count() == 3, "missing stability sort");
    screen.healthNodes = report.at("nodes");
    screen.sort = 2;
    check(screen.gridNodes().value(0) == "Steady", "wrong stability order");
    screen.sort = 1;
    screen.delays = {{"Steady", 80}, {"Fast", 45}};
    check(screen.gridNodes().value(0) == "Fast", "latency order changed");
    screen.smartLevel = 2;
    check(screen.profileState().value("smartLevel", 0) == 2, "level not saved");
    screen.activeSubscription = 0;
    screen.subscriptions = {ml::Subscription{}};
    screen.subscriptions[0].name = "demo";
    screen.refreshHealth({"Fast", "Steady"});
    screen.subscriptions[0].name = "renamed";
    screen.refreshHealth();
    check(screen.healthNodes.size() == 2, "renaming lost a pasted source's history");
    screen.subscriptions[0] = ml::Subscription{};
    screen.subscriptions[0].name = "demo";
    screen.refreshHealth();
    check(screen.healthNodes.empty(), "a reused title inherited unrelated history");

    screen.running = screen.autoOn = screen.optimizing = screen.reconfirm = true;
    screen.remaining = 2;
    const auto generation = screen.generation;
    screen.healthLink = "previous";
    screen.pollLink(true);
    check(screen.generation != generation && !screen.remaining && screen.delays.isEmpty() &&
              !screen.reconfirm && !screen.optimizing && screen.repeat.isActive() && screen.repeat.interval() >= 8000,
          "network handover did not invalidate probes and reschedule");
    screen.delays = {{"Fast", 65}, {"Steady", 47}};
    screen.refreshHealth({"Fast", "Steady"});
    check(screen.healthNodes.empty(), "handover samples polluted the new network");
    screen.repeat.stop();
    screen.running = false;
    screen.selectNode("Steady");
    check(screen.explicitChoice && !screen.autoOn && screen.selected() == "Steady", "manual selection was not pinned");
    screen.selectNode("Fast", true);
    check(screen.explicitChoice && screen.selected() == "Steady", "stale recommendation overwrote a manual pin");
    screen.autoOn = true;
    screen.indexNodes();
    check(!screen.autoOn && screen.explicitChoice && screen.selected() == "Steady", "restored pin lost precedence");
    screen.explicitChoice = false;
    screen.autoOn = true;
    screen.running = true;
    screen.groups.emplace_back().type = "URLTest";
    screen.selectNode("Fast", true);
    check(screen.selected() == "Steady" && !screen.busy, "native automatic group was overridden");
    screen.running = screen.autoOn = false;
}
