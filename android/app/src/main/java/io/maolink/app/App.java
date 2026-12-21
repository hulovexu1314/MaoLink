package io.maolink.app;

import android.app.Application;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.widget.Toast;
import org.json.JSONArray;
import org.json.JSONObject;
import java.util.*;
import java.util.concurrent.*;
import java.util.concurrent.atomic.AtomicBoolean;
import static io.maolink.app.Util.*;
import static io.maolink.app.Profile.*;

public final class App extends Application {
    interface Job { void run() throws Exception; }
    interface Observer { void changed(); void tick(); }
    static final int OFF=0, STARTING=1, ON=2, STOPPING=3;
    static final String[] LEVELS = {"调试","信息","警告","错误","静默"};
    final Handler main = new Handler(Looper.getMainLooper());
    final ScheduledExecutorService worker = Executors.newSingleThreadScheduledExecutor();
    final ExecutorService network = Executors.newFixedThreadPool(4);
    final ExecutorService probes = Executors.newFixedThreadPool(6);
    final Traffic traffic = new Traffic();
    final Subscriptions subs = new Subscriptions(this);
    final Measures tests = new Measures(this);
    final ArrayDeque<JSONObject> events = new ArrayDeque<>();
    volatile JSONObject state = obj();
    volatile Profile profile;
    volatile Core core;
    volatile Vault vault;
    volatile boolean ready, opened, needsVpnLock;
    volatile String loadError = "";
    volatile int status = OFF;
    volatile MaoVpn owner;
    volatile Observer observer;
    private long nextSmart, nextRefresh;
    private int failures;
    volatile long statusRevision,logRevision;
    private final AtomicBoolean redraw = new AtomicBoolean();
    @Override public void onCreate() {
        super.onCreate();
        worker.execute(() -> {
            try {
                vault = new Vault(this);
                JSONObject catalog = json(vault.get("catalog"));
                catalog.remove("device");
                state = catalog;
                Set<String> inUse = new HashSet<>();
                JSONArray entries = array(catalog,"subscriptions");
                for (int i=0;i<entries.length();i++) {
                    JSONObject entry = entries.getJSONObject(i);
                    if (entry.has("blob")) inUse.add(entry.getString("blob"));
                }
                vault.prune(inUse);
                try { traffic.load(vault); } catch (Exception e) { log(2,"本机流量历史未能载入"); }
                try {
                    JSONObject selected=active(state);
                    profile = subs.read(selected);
                    if (profile!=null) profile.normalizeSelection(selected);
                }
                catch (Exception ex) { log(3,"订阅缓存无法读取"); toast("上次的订阅无法载入，请更新或切换订阅"); }
                log(1,"已载入本机设置");
                ready = true;
            } catch (Exception e) {
                loadError = "无法打开本机加密数据，未覆盖原文件。请解锁设备后重新启动。";
            } finally { changed(); }
        });
        worker.scheduleWithFixedDelay(this::pulse,1,1,TimeUnit.SECONDS);
    }
    void ui(Runnable action) { main.post(action); }
    void toast(String message) {
        ui(() -> Toast.makeText(this,message,Toast.LENGTH_SHORT).show());
    }
    void changed() {
        if (redraw.compareAndSet(false,true)) ui(() -> {
            redraw.set(false);
            Observer o = observer;
            if (o != null) o.changed();
        });
    }
    void tick() { ui(() -> { Observer o = observer; if (o != null) o.tick(); }); }
    synchronized void log(int level, String label) {
        if (level < state.optInt("logLevel",1) || level==0 && !state.optBoolean("developerOptions")) return;
        while (events.size() >= 250) events.removeLast();
        events.addFirst(obj("time",System.currentTimeMillis(),"level",level,"event",label));
        ++logRevision;
    }
    synchronized List<JSONObject> events() { return new ArrayList<>(events); }
    synchronized void clearEvents() { events.clear(); ++logRevision; }
    synchronized byte[] report() {
        return bytes(obj("app","MaoLink Android","version",VERSION,"engine",CoreBackend.label(state),
                "connected",status==ON,"count",array(state,"subscriptions").length(),
                "events",new JSONArray(events)));
    }
    void task(Job action, Runnable success) {
        worker.execute(() -> {
            try {
                if (!ready) throw new IllegalArgumentException("本机数据尚未加载");
                action.run();
                if (success!=null) ui(success);
            } catch (Exception ex) {
                log(2,"操作未完成"); toast(message(ex));
            } finally { changed(); }
        });
    }
    void commit(JSONObject next) throws Exception {
        vault.save("catalog",bytes(next));
        state = next;
    }
    void offline() {
        if (status != OFF) throw new IllegalArgumentException("请先断开连接再修改");
    }
    void save(Object... pairs) { edit(false,null,pairs); }
    void edit(boolean needsOff, Runnable done, Object... pairs) {
        task(() -> {
            if (needsOff) offline();
            JSONObject next = set(copy(state),pairs);
            if (next.has("policy")) set(next,"policy",Native.policy(next.getJSONObject("policy")));
            if (needsOff && profile != null) {
                new Core(this,profile,next,active(next),false,true).validate();
            }
            if (!next.optBoolean("keepHosts") && state.optBoolean("keepHosts")) traffic.clear(vault,true);
            commit(next);
            log(0,"设置已保存");
        },done);
    }
    void mode(String mode) {
        task(() -> {
            if (status == STARTING || status == STOPPING) throw new IllegalArgumentException("请稍候");
            if (ConnectionPolicy.strict(state) && !mode.equals("global"))
                throw new IllegalArgumentException("严格防泄漏使用全局代理；允许直连回退后才可切换路由模式");
            JSONObject next = set(copy(state),"mode",mode);
            Core c = core;
            if (c != null) c.mode(mode);
            try { commit(next); }
            catch (Exception failed) {
                if (c != null) c.mode(ConnectionPolicy.mode(state));
                throw failed;
            }
            log(1,"路由模式已切换");
        },null);
    }
    void choose(Profile expected, String group, String choice, boolean automatic, Runnable done) {
        task(() -> {
            if (profile == null || expected != profile || status == STARTING || status == STOPPING)
                throw new IllegalArgumentException("订阅或连接状态已变更，请重试");
            JSONObject next = copy(state), sub = active(next);
            if (automatic && (!profile.automatic.isEmpty() || !sub.optBoolean("smart") || !profile.group(sub).equals(group) || core == null)) return;
            if (!profile.groups.containsKey(group) || (!profile.groups.get(group).contains(choice) &&
                    !(choice.isEmpty() && profile.automatic.contains(group))))
                throw new IllegalArgumentException("节点已失效，请重新选择");
            if (ConnectionPolicy.strict(state) && ConnectionPolicy.directTarget(choice))
                throw new IllegalArgumentException("严格保护禁止直连，请选择代理节点或代理组");
            if (profile.automatic.contains(group) && profile.excluded(sub).contains(choice))
                throw new IllegalArgumentException("此节点已从自动组排除");
            String previous = profile.group(sub), prevChoice = profile.selected(sub);
            set(sub,"group",group,"node",choice);
            if (!automatic) sub.remove("smart");
            Core c = core;
            try {
                if (c != null) {
                    c.choose(group,choice);
                    if (!group.equals(previous)) c.choose(c.via.isEmpty() ? "GLOBAL" : c.via,group);
                }
                commit(next);
            } catch (Exception failed) {
                if (c != null) {
                    c.choose(c.via.isEmpty() ? "GLOBAL" : c.via,previous);
                    c.choose(previous,prevChoice);
                }
                throw failed;
            }
            traffic.current = choice;
            nextSmart = SystemClock.elapsedRealtime()+300000;
            log(1,automatic ? "智能优选已切换节点" : "已选择节点");
        },done);
    }
    void disconnect(String id) {
        task(() -> {
            if (core != null) { core.disconnect(id); log(1,"已关闭选定连接"); }
        },null);
    }
    void started(Core c) {
        traffic.reset(); failures = 0; nextSmart = 0;
        needsVpnLock = false;
        core = c; status = ON; ++statusRevision;
        log(1,c.vpn ? "VPN 已连接" : "本地端口已启动");
        changed();
    }
    void finishTraffic() {
        core = null;
        traffic.end();
        try { traffic.flush(vault,true); } catch (Exception ex) { log(2,"流量统计保存失败"); }
    }
    void stopped() {
        status = OFF;
        ++statusRevision;
        log(1,"已断开连接");
        changed();
    }
    private void pulse() {
        if (!ready) return;
        try {
            long now = SystemClock.elapsedRealtime();
            Core engine = core;
            JSONObject sub = active(state);
            if (status == ON && engine != null) {
                try {
                    if (!engine.alive()) throw new java.io.IOException();
                    traffic.update(engine.snapshot(),state.optBoolean("statistics",true),state.optBoolean("keepHosts"));
                    failures = 0;
                } catch (Exception ex) {
                    if (!engine.alive() || ++failures >= 3) {
                        MaoVpn service = owner;
                        if (service != null) service.failed();
                        return;
                    }
                }
                if (profile != null && observer != null) {
                    String name=profile.selected(sub);
                    try {
                        if (name.isEmpty()) name=profile.group(sub);
                        for (int depth=0;depth<8 && !name.isEmpty() && !profile.protocols.containsKey(name);depth++) {
                            String next=engine.current(name);
                            if (next.isEmpty() || next.equals(name)) break;
                            name=next;
                        }
                        traffic.current=name;
                    } catch (Exception ignored) { traffic.current=""; }
                }
                if (profile != null && profile.automatic.isEmpty() && sub.optBoolean("smart") && now >= nextSmart && !tests.running) {
                    nextSmart = now+300000;
                    tests.start(profile,null,true);
                }
                try { traffic.flush(vault,false); } catch (Exception ex) { log(2,"流量统计保存失败"); }
            }
            if (now >= nextRefresh && (observer != null || status == ON)) {
                nextRefresh = now+60000;
                subs.maintenance();
            }
            if (observer != null) tick();
        } catch (Exception ex) { log(2,"后台任务未完成"); }
    }
}
