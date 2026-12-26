package io.maolink.app;

import android.content.Intent;
import android.net.Uri;
import android.os.SystemClock;
import java.util.*;
import java.util.concurrent.atomic.AtomicBoolean;
import java.util.function.Consumer;
import org.json.JSONArray;
import org.json.JSONObject;
import static io.maolink.app.Util.*;
import static io.maolink.app.Profile.*;

final class Subscriptions {
    private final App app;
    private final AtomicBoolean updating = new AtomicBoolean();
    private final Map<String,Long> attempted = new HashMap<>();
    private volatile boolean launchSync;
    volatile String pending = "";
    Subscriptions(App app) { this.app = app; }
    Profile read(JSONObject entry) throws Exception {
        return !entry.has("blob") ? null : new Profile(entry.getString("blob"),app.vault.get(entry.getString("blob")),entry);
    }
    private static String kind(JSONObject entry) { return entry.optString("kind"); }
    static boolean account(JSONObject entry) { return "account".equals(kind(entry)); }
    static JSONObject accountWithoutProfile(JSONObject state) {
        JSONArray items=array(state,"subscriptions");
        for (int i=0;i<items.length();i++) {
            JSONObject item=items.optJSONObject(i);
            if (item!=null && account(item) && !item.has("blob")) return item;
        }
        return null;
    }
    static String caption(JSONObject item) {
        if (item.optBoolean("snapshot")) return "独立快照";
        switch (kind(item)) {
            case "url": return https(item.optString("origin")).getHost();
            case "file": return "本地文件";
            case "account": return "猫猫云";
            default: return "粘贴导入";
        }
    }
    private void install(JSONObject next, Profile current) throws Exception {
        Profile old = app.profile;
        app.commit(next);
        app.profile = current;
        if (old != current) {
            app.tests.reset();
            app.traffic.end();
        }
    }
    void select(String id, Runnable done) {
        app.task(() -> {
            app.offline();
            JSONObject next = copy(app.state);
            JSONObject item = entry(next,id);
            if (item==null) throw new IllegalArgumentException("订阅已移除");
            Profile target = read(item);
            if (target == null) throw new IllegalArgumentException("请先同步可用节点");
            target.normalizeSelection(item);
            new Core(app,target,next,item,false,true).validate();
            install(set(next,"active",id),target);
            app.log(1,"已切换订阅");
        },done);
    }
    void edit(String id, boolean offline, Runnable done, Object... values) {
        app.task(() -> {
            JSONObject next = copy(app.state);
            JSONObject item = entry(next,id);
            if (item==null) throw new IllegalArgumentException("订阅已移除");
            boolean current = id.equals(next.optString("active"));
            if (offline && current) app.offline();
            set(item,values);
            if (offline && current && app.profile!=null) {
                Profile target = new Profile(app.profile.blob,app.profile.config,item);
                target.normalizeSelection(item);
                new Core(app,target,next,item,false,true).validate();
                install(next,target);
            } else app.commit(next);
        },done);
    }
    void remove(String id) {
        app.task(() -> {
            JSONObject next = copy(app.state);
            JSONArray all = array(next,"subscriptions");
            JSONObject removed = entry(next,id);
            if (removed==null) return;
            for (int i=0;i<all.length();i++) if (id.equals(all.getJSONObject(i).optString("id"))) {
                all.remove(i); break;
            }
            boolean current = next.optString("active").equals(id);
            if (current) {
                app.offline();
                Profile nextProfile = null;
                next.remove("active");
                for (int i=0;i<all.length() && nextProfile==null;i++) try {
                    JSONObject first = all.getJSONObject(i);
                    nextProfile = read(first);
                    if (nextProfile!=null) {
                        nextProfile.normalizeSelection(first);
                        set(next,"active",first.getString("id"));
                    }
                } catch (Exception ignored) { app.log(2,"请手动切换订阅"); }
                install(next,nextProfile);
            } else app.commit(next);
            app.vault.discard(removed.optString("blob"));
            if ("file".equals(kind(removed))) releaseFile(removed);
            app.log(1,"已移除订阅");
        },null);
    }
    static JSONObject source(String type, String origin, String name) {
        return obj("kind",type,"origin",origin,"name",name);
    }
    void refresh(JSONObject input, boolean activate, Runnable success, Consumer<String> failure) {
        submit(input,null,"","",activate,success,failure);
    }
    void submit(JSONObject input, byte[] content, String email, String password, boolean activate,
                Runnable success, Consumer<String> failure) {
        if (!updating.compareAndSet(false,true)) {
            if (failure!=null) failure.accept("有订阅正在更新，请稍候");
            return;
        }
        JSONObject source = copy(input);
        String type = kind(source);
        pending = source.optString("id","new");
        app.changed();
        app.network.execute(() -> {
            try {
                byte[] config;
                if (account(source)) {
                    Account auth = new Account(source);
                    config = auth.sync(email,password);
                    JSONObject info = auth.metadata();
                    for (Iterator<String> it = info.keys();it.hasNext();) {
                        String key = it.next(); set(source,key,info.get(key));
                    }
                } else {
                    byte[] raw = content;
                    if (raw==null && type.equals("file")) {
                        Uri uri = Uri.parse(source.getString("origin"));
                        if (!"content".equals(uri.getScheme())) throw new IllegalArgumentException("请选择系统文档提供的文件");
                        raw = Util.read(app.getContentResolver().openInputStream(uri),LIMIT);
                    }
                    if (raw==null && type.equals("url"))
                        raw = request(https(source.getString("origin")),null,null,15000,LIMIT,source);
                    if (raw==null) throw new IllegalArgumentException("请重新粘贴配置内容");
                    config = Native.parse(raw,source.optBoolean("nodesOnly"));
                }
                Profile parsed = parseProfile(source,config);
                app.worker.execute(() -> {
                    try {
                        replace(source,parsed,activate);
                        finish(success,null,"");
                    } catch (Exception e) { finish(null,failure,message(e)); }
                });
            } catch (Exception | LinkageError e) { finish(null,failure,message(e)); }
        });
    }
    private static Profile parseProfile(JSONObject source,byte[] config) throws Exception {
        if (config==null) return null;
        try { return new Profile(id(),config,obj()); }
        catch (Exception e) {
            if (!account(source)) throw e;
            set(source,"profileIssue","账号配置缺少可用节点或代理组，请检查订阅后重试");
            return null;
        }
    }
    private void saveIssue(JSONObject next,JSONObject item,String issue) throws Exception {
        // Sync can rotate the session even when the new profile is unusable.
        // Commit only credentials, account metadata and the failure reason.
        if (!item.has("blob")) { item.remove("loadedFrom"); item.remove("primary"); }
        set(item,"profileIssue",issue);
        app.commit(next);
        app.log(2,issue);
    }
    void addSnapshot(JSONObject source,byte[] config) throws Exception {
        replace(source,new Profile(id(),config,source),false);
    }
    private void replace(JSONObject source, Profile parsed, boolean activate) throws Exception {
        JSONObject next = copy(app.state);
        JSONArray all = array(next,"subscriptions");
        String sourceId = source.optString("id");
        boolean isNew = sourceId.isEmpty();
        JSONObject item;
        if (isNew) {
            if (all.length()>=100) throw new IllegalArgumentException("最多保存 100 个订阅");
            if (!"text".equals(kind(source)) && bySource(next,kind(source),source.optString("origin"))!=null)
                throw new IllegalArgumentException("此来源已保存，请展开对应的订阅并更新");
            if (account(source)) {
                for (int i=0;i<all.length();i++)
                    if (account(all.getJSONObject(i))) throw new IllegalArgumentException("请退出当前猫猫云账号后再登录");
            }
            sourceId = id();
            item = set(copy(source),"id",sourceId);
            all.put(item);
            set(next,"subscriptions",all);
        } else {
            item = entry(next,sourceId);
            if (item==null || !item.optString("blob").equals(source.optString("blob")))
                throw new IllegalArgumentException("订阅已变更，本次更新已取消");
            if (account(source)) set(item,"token",source.getString("token"),"account",object(source,"account"));
            if ("file".equals(kind(item)) && !item.optString("origin").equals(source.optString("origin"))) {
                if (bySource(next,"file",source.optString("origin"))!=null)
                    throw new IllegalArgumentException("该文件已经用于其他订阅");
                set(item,"origin",source.getString("origin"));
            }
        }
        JSONObject original=entry(app.state,sourceId);
        if (account(item)) {
            launchSync=true;
            if (parsed==null) {
                saveIssue(next,item,source.optString("profileIssue","账号暂未返回节点配置，请稍后重试"));
                return;
            }
        }
        boolean current = next.optString("active").equals(sourceId);
        boolean select = current || (activate || !next.has("active")) && app.status==App.OFF;
        JSONObject candidate=copy(item);
        if (account(item)) set(candidate,"primary",source.optString("primary"));
        try {
            if (current) app.offline();
            if (!candidate.optString("exclude").isEmpty())
                parsed = new Profile(parsed.blob,parsed.config,candidate);
            parsed.normalizeSelection(candidate);
            new Core(app,parsed,next,candidate,false,true).validate();
            if (select) app.offline();
        } catch (Exception e) {
            if (!account(item)) throw e;
            String issue=app.status==App.OFF ? "账号配置未通过内核校验，请检查代理组和分流设置后重新同步"
                    : "当前连接正在使用原配置，请断开后重新同步";
            saveIssue(next,item,issue);
            return;
        }
        if (account(item)) {
            item.remove("profileIssue");
            set(item,"primary",source.optString("primary"),"loadedFrom",source.optString("loadedFrom"));
        }
        if (select) set(next,"active",sourceId);
        String before = item.optString("blob");
        List<String> evicted=Collections.emptyList();
        if (original!=null && !before.isEmpty() && !account(original)) {
            boolean changed=true;
            try { changed=!Arrays.equals(app.vault.get(before),parsed.config); }
            catch (Exception unavailable) { app.log(2,"旧配置暂时无法读取，已保留到历史记录"); }
            if (changed) {
                evicted=LocalVersions.push(next,LocalVersions.version(next,original,before,false));
                before="";
            }
            if (!source.has("mergedFrom")) item.remove("snapshot");
        }
        if ("url".equals(kind(item))) set(item,"usage",object(source,"usage"));
        String name = safeName(item.optString("name"));
        if (name.isEmpty()) name = caption(item);
        String group = parsed.group(candidate);
        boolean keepChoice = parsed.groups.get(group).contains(candidate.optString("node"));
        String choice = parsed.selected(candidate,!keepChoice && ConnectionPolicy.strict(next));
        if (!parsed.automatic.isEmpty()) item.remove("smart");
        set(item,"name",safeName(name),"blob",parsed.blob,"at",System.currentTimeMillis(),
                "count",parsed.protocols.size(),"skipped",parsed.skipped,"rules",parsed.rules,
                "group",group,"node",choice);
        app.vault.save(parsed.blob,parsed.config);
        try {
            if (select) install(next,parsed);
            else app.commit(next);
        } catch (Exception failed) { app.vault.discard(parsed.blob); throw failed; }
        app.vault.discard(before);
        for (String old:evicted) app.vault.discard(old);
        if ("file".equals(kind(item))) {
            try {
                app.getContentResolver().takePersistableUriPermission(
                        Uri.parse(item.optString("origin")),Intent.FLAG_GRANT_READ_URI_PERMISSION);
            } catch (SecurityException unavailable) { app.toast("此文件仅能读取一次，后续可能需要重新选择"); }
        }
        if (original!=null && "file".equals(kind(original)) &&
                !original.optString("origin").equals(item.optString("origin"))) releaseFile(original);
        app.log(1,isNew ? "已导入订阅" : "已更新订阅");
    }
    private void releaseFile(JSONObject item) {
        try {
            app.getContentResolver().releasePersistableUriPermission(
                    Uri.parse(item.optString("origin")),Intent.FLAG_GRANT_READ_URI_PERMISSION);
        } catch (SecurityException ignored) {}
    }
    private void finish(Runnable success, Consumer<String> failure, String error) {
        pending = "";
        updating.set(false);
        if (!error.isEmpty()) app.log(2,"订阅导入或更新失败，原配置未改动");
        app.ui(() -> {
            if (success!=null) success.run();
            if (failure!=null && !error.isEmpty()) failure.accept(error);
            app.changed();
        });
    }
    private long nextUsage;
    void refreshUsage(boolean manual) {
        JSONObject selected=active(app.state);
        if (!account(selected)) return;
        long now=SystemClock.elapsedRealtime(), age=System.currentTimeMillis()-object(selected,"account").optLong("usageAt");
        if (!manual && (!launchSync && app.status==App.OFF || now<nextUsage || age>=0 && age<300000)) return;
        if (!updating.compareAndSet(false,true)) {
            if (manual) app.toast("订阅正在更新，请稍候");
            return;
        }
        nextUsage=now+300000;
        app.network.execute(()->{
            try {
                Account account=new Account(selected);
                account.refreshUsage();
                JSONObject data=account.metadata();
                app.worker.execute(()->{
                    try {
                        JSONObject next=copy(app.state), item=entry(next,selected.optString("id"));
                        if (item==null || !item.optString("token").equals(selected.optString("token"))) return;
                        JSONObject info=object(data,"account");
                        set(item,"account",info,"token",data.getString("token"));
                        app.commit(next);
                        if (manual) app.toast(info.optLong("usageAt")!=object(selected,"account").optLong("usageAt")
                                ?"套餐用量已刷新":"服务未返回新用量");
                        app.changed();
                    } catch (Exception e) { if (manual) app.toast("用量保存失败"); }
                    finally { updating.set(false); }
                });
            } catch (Exception e) {
                updating.set(false);
                if (manual) app.toast("刷新用量失败，已保留上次数据");
            }
        });
    }
    void maintenance() {
        JSONObject state = app.state, selected = active(state);
        JSONArray all = array(state,"subscriptions");
        // A 2.5.0 login with no usable nodes had a session but no active ID.
        // Recover once on startup without replacing a manual subscription.
        if (!launchSync && !selected.has("id") && app.status==App.OFF && !updating.get()) {
            JSONObject item=accountWithoutProfile(state);
            if (item!=null && !item.optString("token").isEmpty()) {
                launchSync=true;
                refresh(item,false,()->{
                    JSONObject saved=entry(app.state,item.optString("id"));
                    if (saved!=null && saved.has("blob")) app.toast("账号已同步，"+saved.optInt("count")+" 个节点");
                },app::toast);
                return;
            }
        }
        if (updating.get()) return;
        if (account(selected) && !launchSync && app.status==App.OFF) {
            launchSync=true;
            refresh(selected,false,null,null);
            return;
        }
        for (int i=0;i<all.length();i++) {
            JSONObject item = all.optJSONObject(i);
            if (item == null || !"url".equals(kind(item)) || !expired(item.optLong("at"),item.optInt("hours"))) continue;
            String id = item.optString("id");
            if (id.equals(state.optString("active")) && app.status!=App.OFF) continue;
            long now = SystemClock.elapsedRealtime();
            if (now<attempted.getOrDefault(id,0L)) continue;
            attempted.put(id,now+900000);
            refresh(item,false,null,null);
            return;
        }
    }
}
