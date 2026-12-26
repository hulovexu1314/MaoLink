package io.maolink.app;

import android.os.SystemClock;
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
    private final AtomicInteger epoch = new AtomicInteger();
    final ConcurrentHashMap<String,Integer> delays = new ConcurrentHashMap<>();
    final NodeHealth health=new NodeHealth();
    private NodeHealth.Link observed;
    private Profile indexed;
    private long checkAt,stableAt,refreshAt;
    private boolean unified;
    private volatile boolean retry;
    private volatile boolean optimizing;
    volatile int count;
    volatile boolean running;
    Measures(App app) { this.app = app; }
    void stop() { cancel.set(true); epoch.incrementAndGet(); retry=false; }
    int revision() { return epoch.get(); }
    static boolean eligible(Profile profile,JSONObject sub,String group,String choice,boolean strict) {
        return profile!=null && profile.automatic.isEmpty() && sub.optBoolean("smart") &&
                profile.group(sub).equals(group) && profile.protocols.containsKey(choice) &&
                profile.groups.get(group).contains(choice) && profile.allowed(group,choice,strict) &&
                !profile.excluded(sub).contains(choice);
    }
    void reset() { stop(); delays.clear(); indexed=null; retry=false; health.invalidate(); }
    void preferenceChanged() {
        if (optimizing) stop();
        retry=false;
        health.reason="";
    }
    boolean stable(long now) { return observed!=null && !observed.offline() && now>=stableAt; }
    // Called from App.worker. A physical switch invalidates the entire round,
    // even if it happened while a temporary measurement core was running.
    void monitor(long now) {
        if (now<checkAt && indexed==app.profile && unified==app.state.optBoolean("unified",true)) return;
        observe(NodeHealth.link(app),now);
    }
    boolean handover(NodeHealth.Link next,long now) {
        checkAt=now+5000;
        boolean moved=observed!=null && !next.same(observed);
        observed=next;
        if (!moved) return false;
        reset();
        stableAt=now+8000;
        return true;
    }
    private void observe(NodeHealth.Link next,long now) {
        boolean method=app.state.optBoolean("unified",true);
        if (handover(next,now)) {
            app.nextSmart=stableAt;
            health.reason=next.offline()?"未检测到网络，暂停记录健康度":
                    active(app.state).optBoolean("smart") && app.status==App.ON ?
                            "网络已变化，稳定后将自动复测":"网络已变化，已更新健康度";
        }
        if (indexed!=null && method!=unified) reset();
        if (app.profile==null || (indexed==app.profile && now<refreshAt)) return;
        indexed=app.profile;
        unified=method;
        refreshAt=now+900000;
        try { health.evaluate(app,next,obj(),false,false,""); }
        catch (Exception failed) { app.log(2,"节点健康度载入失败"); }
        app.changed();
    }
    private void finishRound(Profile profile,Core live,String group,String initial,boolean smart,
                             List<String> targets,NodeHealth.Link origin,boolean method) {
        try {
            if (cancel.get() || app.profile!=profile || live!=app.core || method!=app.state.optBoolean("unified",true)) return;
            long now=SystemClock.elapsedRealtime();
            NodeHealth.Link current=NodeHealth.link(app);
            observe(current,now);
            if (cancel.get() || !origin.same(current) || !stable(now)) {
                if (smart) app.nextSmart=now+12000;
                if (!origin.same(current) || !stable(now)) health.reason="网络尚未稳定，本轮未计入健康度";
                return;
            }
            JSONObject sub=active(app.state);
            if (smart && (!sub.optBoolean("smart") || !profile.automatic.isEmpty() ||
                    !group.equals(profile.group(sub)) || !initial.equals(profile.selected(sub,ConnectionPolicy.strict(app.state))))) return;
            JSONObject round=obj();
            for (String name:targets) if (profile.protocols.containsKey(name) && delays.containsKey(name))
                set(round,name,delays.get(name));
            if (round.length()==0) return;
            JSONObject report=health.evaluate(app,current,round,smart,retry,initial);
            app.log(1,report.optBoolean("outage")?"本轮全部超时，未计入健康度":"节点测速完成");
            if (smart && !cancel.get() && app.status==App.ON) {
                retry=report.optBoolean("retry");
                app.nextSmart=now+(retry?12000:300000);
                String best=report.optString("pick");
                if (!best.isEmpty() && !initial.equals(best) && targets.contains(best))
                    app.choose(profile,group,best,true,null);
            }
        } catch (Exception failed) {
            app.log(2,"未能计算节点健康度");
        } finally {
            running=false;
            app.changed();
        }
    }
    String progress() { return finished.get()+" / "+count; }
    synchronized void start(Profile profile, String single, boolean smart) {
        if (profile == null || app.profile != profile || running || app.status == App.STOPPING ||
                app.status == App.STARTING) return;
        JSONObject state = app.state, sub = active(state);
        String group = profile.group(sub), initial = profile.selected(sub,ConnectionPolicy.strict(state));
        if (smart && (!profile.automatic.isEmpty() || !sub.optBoolean("smart"))) return;
        Set<String> exclusions = profile.excluded(sub);
        List<String> targets = new ArrayList<>();
        if (single != null) targets.add(single);
        else for (String name : profile.groups.get(group)) {
            if (!profile.protocols.containsKey(name) || exclusions.contains(name) ||
                    !profile.allowed(group,name,ConnectionPolicy.strict(state))) continue;
            targets.add(name);
        }
        if (targets.isEmpty()) { if (!smart) app.toast("此组没有可测速的节点"); return; }
        epoch.incrementAndGet();
        if (!smart) retry=false;
        cancel.set(false); finished.set(0); count = targets.size(); optimizing=smart; running = true;
        for (String name : targets) delays.remove(name);
        app.changed();
        final Core live = app.core;
        app.network.execute(() -> {
            Core temp = null;
            boolean completed=false;
            try {
                if (cancel.get() || app.profile != profile || smart && live==null) return;
                NodeHealth.Link origin=NodeHealth.link(app);
                if (live == null) {
                    temp = new Core(app,profile,state,sub,false,true);
                    temp.start(-1,cancel);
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
                            int ms = engine.delay(profile.runtimeChoice(group,name));
                            if (cancel.get() || profile != app.profile) break;
                            delays.put(name,ms);
                            if (finished.incrementAndGet()%5==0 || single != null) app.tick();
                        }
                    } finally { done.countDown(); }
                });
                done.await();
                if (!cancel.get() && app.profile == profile && finished.get()==targets.size()) {
                    if (temp!=null) { temp.close(); temp=null; }
                    app.worker.execute(()->finishRound(profile,live,group,initial,smart,targets,origin,state.optBoolean("unified",true)));
                    completed=true;
                }
            } catch (Exception error) {
                if (!cancel.get()) {
                    app.log(2,"节点测速未完成");
                    if (!smart) app.toast(message(error));
                }
            } finally {
                if (temp!=null) temp.close();
                if (!completed) {
                    running = false;
                    app.changed();
                }
            }
        });
    }
}
