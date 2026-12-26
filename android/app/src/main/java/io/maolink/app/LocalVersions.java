package io.maolink.app;

import org.json.JSONArray;
import org.json.JSONObject;
import java.io.ByteArrayOutputStream;
import java.util.*;
import static io.maolink.app.Profile.*;
import static io.maolink.app.Util.*;

// Snapshots own distinct encrypted blobs. A failed catalog commit must never
// orphan the previous subscription or unlink any of the retained versions.
final class LocalVersions {
    static final int MANUAL=10, AUTO=12, PER_SOURCE=3;
    private static final String[] PREFS={"node","group","smart","smartLevel","exclude","nodesOnly"};
    private LocalVersions() {}
    private static void preferences(JSONObject from,JSONObject to) {
        for (String key:PREFS) if (from.has(key)) set(to,key,from.opt(key));
    }
    static JSONObject version(JSONObject state,JSONObject item,String blob,boolean manual) {
        if (Subscriptions.account(item) || !item.has("blob")) throw new IllegalArgumentException("请选择普通订阅");
        JSONObject policy=object(state,"policy");
        JSONObject out=obj("name",item.optString("name"),"count",item.optInt("count"),"sourceId",item.optString("id"),
                "blob",blob,"manual",manual,"created",System.currentTimeMillis(),
                "rules",array(policy,"rules"),"rulesEnabled",policy.optBoolean("rulesEnabled"),
                "services",object(policy,"services"));
        preferences(item,out);
        return out;
    }
    // Return evictions for disposal *after* the new catalog is committed.
    static List<String> push(JSONObject next,JSONObject version) {
        JSONArray old=array(next,"localVersions"), keep=new JSONArray().put(version);
        ArrayList<String> expired=new ArrayList<>();
        boolean manual=version.optBoolean("manual");
        int saved=manual?1:0, history=manual?0:1, same=history;
        for (int i=0;i<old.length();i++) {
            JSONObject v=old.optJSONObject(i);
            if (v.optBoolean("manual")) {
                if (++saved>MANUAL) throw new IllegalArgumentException("已保存 10 份手动备份，请先删除一份");
            } else if ((v.optString("sourceId").equals(version.optString("sourceId")) && ++same>PER_SOURCE)
                    || ++history>AUTO) {
                expired.add(v.optString("blob"));
                continue;
            }
            keep.put(v);
        }
        set(next,"localVersions",keep);
        return expired;
    }
    static void backup(App app,JSONObject requested) {
        app.task(()->{
            JSONObject next=copy(app.state), item=unchanged(next,requested);
            String blob=id();
            push(next,version(next,item,blob,true));
            byte[] config=app.vault.get(item.getString("blob"));
            app.vault.save(blob,config);
            try { app.commit(next); }
            catch (Exception ex) { app.vault.discard(blob); throw ex; }
            app.log(1,"已创建本机订阅备份");
        },()->app.toast("已加密保存到「备份与历史」"));
    }
    private static JSONObject unchanged(JSONObject state,JSONObject old) {
        JSONObject item=entry(state,old.optString("id"));
        if (item==null || !item.has("blob") || !item.optString("blob").equals(old.optString("blob")))
            throw new IllegalArgumentException("订阅已变更，请重新选择");
        return item;
    }
    static void merge(App app,List<JSONObject> items,String name) {
        app.task(()->{
            JSONObject result=snapshot(app.state,name);
            JSONArray links=new JSONArray();
            for (JSONObject item:items) {
                if (Subscriptions.account(item)) { links=null; break; }
                links.put(item.getString("id"));
            }
            // replace() records even an implicit first node. Track a deliberate
            // manual selection separately so updating that first source works.
            if (links!=null) set(result,"mergedFrom",links,"mergePinned",false);
            app.subs.addSnapshot(result,mergeData(app,items));
        },()->app.toast("已保存合并快照，原订阅保持不变"));
    }
    private static byte[] mergeData(App app,List<JSONObject> items) throws Exception {
        ByteArrayOutputStream data=new ByteArrayOutputStream();
        data.write('[');
        for (JSONObject old:items) {
            JSONObject item=unchanged(app.state,old);
            byte[] config=app.vault.get(item.getString("blob"));
            if (data.size()+config.length+2>2*LIMIT)
                throw new IllegalArgumentException("所选配置总大小超过 24 MB，请减少订阅数量");
            if (data.size()>1) data.write(',');
            data.write(config);
        }
        data.write(']');
        return Native.merge(data.toByteArray());
    }
    static List<JSONObject> linked(JSONObject state,JSONObject target) {
        JSONArray links=array(target,"mergedFrom");
        if (!target.optBoolean("snapshot") || !"text".equals(target.optString("kind")) ||
                links.length()<2 || links.length()>20) throw new IllegalArgumentException("请重新选择合并来源");
        HashSet<String> seen=new HashSet<>();
        seen.add(target.optString("id"));
        ArrayList<JSONObject> items=new ArrayList<>();
        for (int i=0;i<links.length();i++) {
            String key=links.optString(i);
            JSONObject source=entry(state,key);
            if (source==null || !seen.add(key) || Subscriptions.account(source) || !source.has("blob"))
                throw new IllegalArgumentException("合并来源已移除或不可用，已保留快照。请重新选择来源合并");
            items.add(source);
        }
        return items;
    }
    private static String node(byte[] profile,String name) throws Exception {
        JSONArray nodes=json(profile).getJSONArray("proxies");
        for (int i=0;i<nodes.length();i++) {
            JSONObject n=nodes.getJSONObject(i);
            if (name.equals(n.optString("name"))) return n.toString();
        }
        return "";
    }
    static void checkSelection(JSONObject target,byte[] original,byte[] result) throws Exception {
        String selected=target.optString("node");
        // On pre-marker snapshots we cannot disambiguate a manual choice.
        if (selected.isEmpty() || target.optBoolean("smart") || !target.optBoolean("mergePinned",true)) return;
        String before=node(original,selected);
        if (before.isEmpty() || !before.equals(node(result,selected)))
            throw new IllegalArgumentException("所选节点已更改或移除。已保留快照，请改选其他节点或另建合并订阅");
    }
    static void refresh(App app,JSONObject requested) {
        app.task(()->{
            JSONObject target=unchanged(app.state,requested);
            if (target.optString("id").equals(app.state.optString("active"))) app.offline();
            byte[] result=mergeData(app,linked(app.state,target));
            byte[] original=app.vault.get(target.getString("blob"));
            if (Arrays.equals(original,result)) {
                app.toast("来源节点未发生变化");
                return;
            }
            checkSelection(target,original,result);
            app.subs.addSnapshot(target,result);
            app.toast("已按本机最新来源重新合并");
        },null);
    }
    static JSONObject snapshot(JSONObject state,String requested) {
        String name=safeName(requested);
        if (name.isEmpty()) throw new IllegalArgumentException("请填写订阅名称");
        HashSet<String> taken=new HashSet<>();
        JSONArray subscriptions=array(state,"subscriptions");
        for (int i=0;i<subscriptions.length();i++)
            taken.add(subscriptions.optJSONObject(i).optString("name").toLowerCase(Locale.ROOT));
        String title=name;
        for (int i=2;taken.contains(title.toLowerCase(Locale.ROOT));i++)
            title=shorten(name,56)+" ("+i+")";
        return set(Subscriptions.source("text","",title),"snapshot",true);
    }
    private static String shorten(String text,int n) {
        if (text.length()<=n) return text;
        return text.substring(0,Character.isHighSurrogate(text.charAt(n-1))?n-1:n);
    }
    static void restore(App app,JSONObject requested) {
        app.task(()->{
            JSONObject record=find(app.state,requested,false);
            JSONObject item=snapshot(app.state,shorten(record.optString("name"),56)+" · 恢复");
            preferences(record,item);
            app.subs.addSnapshot(item,app.vault.get(record.getString("blob")));
        },()->app.toast("已恢复为独立副本，可在订阅列表切换"));
    }
    static JSONObject rules(JSONObject state,JSONObject requested) {
        JSONObject record=find(state,requested,false);
        return set(copy(object(state,"policy")),"rulesEnabled",record.optBoolean("rulesEnabled"),"rules",array(record,"rules"));
    }
    static JSONObject services(JSONObject state,JSONObject requested) {
        JSONObject record=find(state,requested,false);
        if (record.optJSONObject("services")==null) throw new IllegalArgumentException("此版本未备份服务分流");
        return set(copy(object(state,"policy")),"services",object(record,"services"));
    }
    static JSONObject find(JSONObject state,JSONObject requested,boolean remove) {
        JSONArray versions=array(state,"localVersions");
        for (int i=0;i<versions.length();i++) {
            JSONObject v=versions.optJSONObject(i);
            if (v.optString("blob").equals(requested.optString("blob"))) {
                if (remove) versions.remove(i);
                return v;
            }
        }
        throw new IllegalArgumentException("备份已变更，请重新选择");
    }
    static void delete(App app,JSONObject requested) {
        app.task(()->{
            JSONObject next=copy(app.state), record=find(next,requested,true);
            app.commit(next);
            app.vault.discard(record.optString("blob"));
        },()->app.toast("已删除备份"));
    }
}
