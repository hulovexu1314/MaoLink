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
    Runnable refreshTile;
    long nextSmart;
    private long nextRefresh;
    private int failures;
    volatile long statusRevision,logRevision;
    private final AtomicBoolean redraw = new AtomicBoolean();
    @Override public void onCreate() {
        super.onCreate();
        load();
        worker.scheduleWithFixedDelay(this::pulse,1,1,TimeUnit.SECONDS);
    }
    void load() {
        loadError = "";
        worker.execute(() -> {
            if (ready) return;
            try {
                vault = new Vault(this);
                JSONObject catalog = vault.loadCatalog();
                catalog.remove("device");
                state = catalog;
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
                loadError = "无法读取订阅索引或本机加密数据，已保留原文件。请解锁设备或恢复索引后点此重试。";
            } finally { changed(); }
        });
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
            if (refreshTile!=null) refreshTile.run();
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
        if (state.optBoolean("unified",true)!=next.optBoolean("unified",true)) tests.reset();
        JSONObject before=active(state), after=active(next);
        if (before.optBoolean("smart")!=after.optBoolean("smart") ||
                before.optInt("smartLevel",1)!=after.optInt("smartLevel",1)) {
            nextSmart=0;
            tests.preferenceChanged();
        }
        state = next;
    }
    void offline() {
        if (status != OFF) throw new IllegalArgumentException("请先断开连接再修改");
    }
    void save(Object... pairs) { edit(false,null,pairs); }
    void edit(boolean needsOff, Runnable done, Object... pairs) {
        task(() -> applyEdit(needsOff,pairs),done);
    }
    void saveService(Profile expected,JSONObject previous,String id,Object binding) {
        task(()->{
            if (profile!=expected || !object(state,"policy").toString().equals(previous.toString()) ||
                    ServiceRouting.stale(profile,binding))
                throw new IllegalArgumentException("订阅或设置已变更，请重新选择服务出口");
            JSONObject next=copy(previous), services=object(next,"services");
            if ("".equals(binding)) services.remove(id); else set(services,id,binding);
            applyEdit(true,"policy",set(next,"services",services));
        },()->toast("服务分流已保存"));
    }
    void restorePolicy(JSONObject record,boolean services) {
        // Lookup and commit on the same worker. A refresh may have evicted this
        // version while the user was reading the confirmation dialog.
        task(()->applyEdit(true,"policy",services?LocalVersions.services(state,record):LocalVersions.rules(state,record)),
                ()->toast(services?"服务分流已恢复":"自定义规则已恢复"));
    }
    private void applyEdit(boolean needsOff,Object... pairs) throws Exception {
        if (needsOff) offline();
        JSONObject next = set(copy(state),pairs);
        if (next.has("policy")) set(next,"policy",Native.policy(next.getJSONObject("policy")));
        if (needsOff && profile != null) {
            new Core(this,profile,next,active(next),false,true).validate();
        }
        if (!next.optBoolean("keepHosts") && state.optBoolean("keepHosts")) traffic.clear(vault,true);
        commit(next);
        log(0,"设置已保存");
    }
    void mode(String mode) {
        task(() -> {
            if (status == STARTING || status == STOPPING) throw new IllegalArgumentException("请稍候");
            if (ConnectionPolicy.strict(state) && !mode.equals("global"))
                throw new IllegalArgumentException("严格防泄漏使用全局代理；允许直连回退后才可切换路由模式");
            JSONObject next = set(copy(state),"mode",mode);
            Core c = core;
            if (c != null) applyMode(c,mode);
            try { commit(next); }
            catch (Exception failed) {
                if (c != null) applyMode(c,ConnectionPolicy.mode(state));
                throw failed;
            }
            log(1,"路由模式已切换");
        },null);
    }
    private void applyMode(Core c,String mode) {
        try { c.mode(mode); }
        catch (IllegalArgumentException uncertain) {
            // The engine may have switched before its acknowledgement was lost.
            // Retire both the session and its socket before another command.
            MaoVpn.stop(this);
            c.close();
            throw new IllegalArgumentException("无法确认内核路由模式，已断开连接，请重新连接");
        }
    }
    private static final class SelectorChange {
        final String group, before, after;
        final boolean automatic;
        boolean writePending;
        SelectorChange(Core engine,String group,boolean automatic,String after) throws Exception {
            this.group=group;
            this.automatic=automatic;
            this.after=after;
            before=engine.selection(group,automatic);
        }
        void apply(Core engine,String choice) throws Exception {
            writePending=true;
            engine.choose(group,choice);
            writePending=false;
            if (!choice.equals(engine.selection(group,automatic)))
                throw new IllegalArgumentException("无法确认代理组的当前选择");
        }
    }
    private void chooseAndSave(Core engine,JSONObject next,String group,String choice,boolean changeGroup) throws Exception {
        // Snapshot every selector before the first write. The old group may
        // itself use the target, so restoring only GLOBAL cannot undo a change.
        SelectorChange[] changes = new SelectorChange[changeGroup ? 2 : 1];
        changes[0] = new SelectorChange(engine,group,profile.automatic.contains(group),profile.runtimeChoice(group,choice));
        if (changeGroup)
            changes[1] = new SelectorChange(engine,engine.via.isEmpty() ? "GLOBAL" : engine.via,false,group);
        int attempted=0;
        try {
            for (SelectorChange change : changes) {
                ++attempted; // Even a timed-out request may have taken effect.
                if (!change.before.equals(change.after)) change.apply(engine,change.after);
            }
            commit(next);
        } catch (Exception failed) {
            // A timed-out PUT or DELETE may still execute after any rollback.
            // Retire that core immediately. If only a read-back or the local
            // save failed, all writes completed and can be reversed safely.
            boolean writePending=attempted>0 && changes[attempted-1].writePending;
            boolean restored=!writePending;
            while (!writePending && attempted>0) {
                SelectorChange change=changes[--attempted];
                if (change.before.equals(change.after)) continue;
                try { change.apply(engine,change.before); }
                catch (Exception uncertain) { restored=false; }
            }
            if (!restored) {
                MaoVpn.stop(this);
                engine.close();
                throw new IllegalArgumentException("无法确认原代理组已恢复，已断开连接，请重新连接");
            }
            throw failed;
        }
    }
    void choose(Profile expected, String group, String choice, boolean automatic, Runnable done) {
        final Core measured=automatic?core:null;
        final long revision=statusRevision;
        final int level=automatic?active(state).optInt("smartLevel",1):1;
        final int epoch=tests.revision();
        task(() -> {
            // Drop a stale recommendation if the user reconnected or changed
            // the profile or sensitivity before this worker task began.
            if (automatic && (measured!=core || revision!=statusRevision || profile!=expected || tests.revision()!=epoch ||
                    status!=ON || active(state).optInt("smartLevel",1)!=level)) return;
            if (profile == null || expected != profile || status == STARTING || status == STOPPING)
                throw new IllegalArgumentException("订阅或连接状态已变更，请重试");
            JSONObject next = copy(state), sub = active(next);
            if (automatic && (core==null || !Measures.eligible(profile,sub,group,choice,ConnectionPolicy.strict(state)))) return;
            if (!profile.groups.containsKey(group) || (!profile.groups.get(group).contains(choice) &&
                    !(choice.isEmpty() && profile.automatic.contains(group))))
                throw new IllegalArgumentException("节点已失效，请重新选择");
            if (!profile.allowed(group,choice,ConnectionPolicy.strict(state)) ||
                    choice.isEmpty() && ConnectionPolicy.strict(state) && profile.first(group,true).isEmpty())
                throw new IllegalArgumentException("严格保护下此选项没有可用代理，请重新选择");
            String previous = profile.group(sub);
            set(sub,"group",group,"node",choice);
            if (sub.has("mergedFrom")) set(sub,"mergePinned",!automatic && !choice.isEmpty());
            if (!automatic) sub.remove("smart");
            Core c = core;
            if (c == null) commit(next);
            else chooseAndSave(c,next,group,choice,!group.equals(previous));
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
            MaoVpn vpn=owner;
            if (status==ON && vpn!=null && !vpn.verifyProtection()) return;
            if (profile!=null && (observer!=null || tests.running || (status==ON && sub.optBoolean("smart"))))
                tests.monitor(now);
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
                    String name=profile.runtimeChoice(profile.group(sub),profile.selected(sub,ConnectionPolicy.strict(state)));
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
                if (profile != null && profile.automatic.isEmpty() && sub.optBoolean("smart") &&
                        now >= nextSmart && !tests.running && tests.stable(now)) {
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
