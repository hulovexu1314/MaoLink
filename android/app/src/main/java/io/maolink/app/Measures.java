package io.maolink.app;

import java.util.*;
import java.util.concurrent.*;
import java.util.concurrent.atomic.*;
import org.json.JSONObject;
import static io.maolink.app.Util.*;
import static io.maolink.app.Profile.active;

final class Measures {
    private final App app;
    private final AtomicBoolean cancel = new AtomicBoolean();
    private final AtomicInteger finished = new AtomicInteger();
    final ConcurrentHashMap<String,Integer> delays = new ConcurrentHashMap<>();
    volatile int count;
    volatile boolean running;
    Measures(App app) { this.app = app; }
    void stop() { cancel.set(true); }
    void reset() { stop(); delays.clear(); }
    String progress() { return finished.get()+" / "+count; }
    synchronized void start(Profile profile, String single, boolean smart) {
        if (profile == null || app.profile != profile || running || app.status == App.STOPPING ||
                app.status == App.STARTING) return;
        JSONObject state = app.state, sub = active(state);
        String group = profile.group(sub), initial = profile.selected(sub);
        if (smart && (!profile.automatic.isEmpty() || !profile.protocols.containsKey(initial))) return;
        Set<String> exclusions = profile.excluded(sub);
        List<String> targets = new ArrayList<>();
        if (single != null) targets.add(single);
        else for (String name : profile.groups.get(group)) {
            if (!profile.protocols.containsKey(name) || exclusions.contains(name)) continue;
            targets.add(name);
        }
        if (targets.isEmpty()) { if (!smart) app.toast("此组没有可测速的节点"); return; }
        cancel.set(false); finished.set(0); count = targets.size(); running = true;
        for (String name : targets) delays.remove(name);
        app.changed();
        final Core live = app.core;
        app.network.execute(() -> {
            Core temp = null;
            try {
                if (cancel.get() || app.profile != profile || smart && live==null) return;
                if (live == null) {
                    temp = new Core(app,profile,state,sub,false,true);
                    temp.start(profile,sub,-1,cancel);
                }
                final Core engine = live==null ? temp : live;
                int limit = Math.min(targets.size(),Math.min(6,Math.max(1,state.optInt("parallel",3))));
                AtomicInteger cursor = new AtomicInteger();
                CountDownLatch done = new CountDownLatch(limit);
                for (int k=0;k<limit;k++) app.probes.execute(() -> {
                    try {
                        while (!cancel.get() && profile == app.profile) {
                            int index = cursor.getAndIncrement();
                            if (index>=targets.size()) break;
                            String name = targets.get(index);
                            int ms = engine.delay(name);
                            if (cancel.get() || profile != app.profile) break;
                            delays.put(name,ms);
                            if (finished.incrementAndGet()%5==0 || single != null) app.tick();
                        }
                    } finally { done.countDown(); }
                });
                done.await();
                if (!cancel.get() && app.profile == profile) {
                    app.log(1,"节点测速完成");
                    if (smart && engine == app.core && initial.equals(profile.selected(active(app.state)))) {
                        String best = initial;
                        int bestTime = Integer.MAX_VALUE;
                        for (String name : targets) {
                            int time = delays.getOrDefault(name,-1);
                            if (time>0 && time<bestTime) { best = name; bestTime = time; }
                        }
                        int current = exclusions.contains(initial) ? -1 : delays.getOrDefault(initial,-1);
                        if (!best.equals(initial) && (current<=0 || current-bestTime>30))
                            app.choose(profile,group,best,true,null);
                    }
                }
            } catch (Exception error) {
                if (!cancel.get()) {
                    app.log(2,"节点测速未完成");
                    if (!smart) app.toast(message(error));
                }
            } finally {
                if (temp!=null) temp.close();
                running = false;
                app.changed();
            }
        });
    }
}
