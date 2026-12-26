package io.maolink.app;

import android.app.AlertDialog;
import android.widget.*;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.util.*;
import org.json.*;
import static android.view.ViewGroup.LayoutParams.*;
import static io.maolink.app.Util.*;

/** Share service IDs and domain suffixes with the native configuration compiler. */
final class ServiceRouting {
    private static final String[] TARGETS={"","PROXY","DIRECT","REJECT","LANDING"};
    private static final String[] LABELS={"跟随订阅","代理","直连","拒绝","落地代理"};
    // Same type/server/port encoding as ml::serviceEndpointId. Credentials,
    // usage and transient profile identifiers never participate in this key.
    static String endpointId(JSONArray endpoint) {
        if (endpoint==null || endpoint.length()!=3 || endpoint.optString(0).isEmpty() ||
                endpoint.optString(1).isEmpty() || endpoint.optInt(2)<1 || endpoint.optInt(2)>65535) return "";
        String raw=endpoint.optString(0)+"\n"+endpoint.optString(1)+"\n"+endpoint.optInt(2);
        try {
            byte[] digest=MessageDigest.getInstance("SHA-256").digest(bytes(raw));
            StringBuilder hex=new StringBuilder(64);
            for (byte b:digest) hex.append(Character.forDigit((b>>4)&15,16)).append(Character.forDigit(b&15,16));
            return hex.toString();
        } catch (NoSuchAlgorithmException unavailable) { return ""; }
    }
    static Object bind(Profile profile,String target) {
        if (!target.startsWith("NODE:")) return target;
        String key=profile==null?"":endpointId(profile.endpoints.optJSONArray(target.substring(5)));
        if (key.isEmpty()) throw new IllegalArgumentException("无法确认节点地址，请更新订阅或选择其他出口");
        return obj("target",target,"endpointId",key);
    }
    static boolean stale(Profile profile,Object selection) {
        if (!(selection instanceof JSONObject)) return false;
        JSONObject binding=(JSONObject)selection;
        String target=binding.optString("target");
        if (profile==null || !target.startsWith("NODE:")) return true;
        String key=endpointId(profile.endpoints.optJSONArray(target.substring(5)));
        return key.isEmpty() || !key.equals(binding.optString("endpointId"));
    }
    static boolean unavailable(Profile profile,JSONObject services) {
        for (Iterator<String> it=services.keys();it.hasNext();) {
            Object entry=services.opt(it.next());
            if (stale(profile,entry)) return true;
            if (!(entry instanceof String)) continue;
            String target=(String)entry;
            if (target.startsWith("NODE:") && (profile==null || !profile.protocols.containsKey(target.substring(5)))) return true;
            if (target.startsWith("GROUP:") && (profile==null || !profile.groups.containsKey(target.substring(6)))) return true;
        }
        return false;
    }
    static String describe(Profile profile,String target) {
        if (target.startsWith("NODE:")) {
            String name=target.substring(5);
            return (profile!=null && profile.protocols.containsKey(name)?"节点 · ":"已失效，拒绝 · ")+name;
        }
        if (target.startsWith("GROUP:")) {
            String name=target.substring(6);
            return (profile!=null && profile.groups.containsKey(name)?"组 · ":"已失效，拒绝 · ")+name;
        }
        return LABELS[index(TARGETS,target)];
    }
    static void render(Ui ui,JSONObject policy) {
        ui.heading(ui.body,"服务分流");
        ui.hint(ui.body,"按常用域名匹配，适用于所有订阅。规则模式下先匹配自定义规则，再匹配服务，最后匹配订阅。指定出口失效时拒绝对应请求。");
        JSONArray services;
        try { services=Native.serviceCatalog(); }
        catch (JSONException | LinkageError failed) { ui.hint(ui.body,"无法载入服务列表"); return; }
        LinearLayout card=ui.card();
        for (int i=0;i<services.length();i++) {
            JSONObject entry=services.optJSONObject(i);
            if (entry==null) continue;
            String id=entry.optString("id");
            Object stored=object(policy,"services").opt(id);
            String selected=stored instanceof JSONObject?((JSONObject)stored).optString("target"):stored instanceof String?(String)stored:"";
            boolean invalid=stale(ui.profile,stored);
            if (i>0) ui.rule(card,47);
            ui.link(card,entry.optString("icon"),entry.optString("name"),entry.optString("examples")+
                    "\n→ "+describe(invalid?null:ui.profile,selected),()->choose(ui,policy,entry,selected,invalid));
        }
    }
    private static void choose(Ui ui,JSONObject policy,JSONObject entry,String selected,boolean invalid) {
        String name=entry.optString("name"),id=entry.optString("id");
        List<String> targets=new ArrayList<>(Arrays.asList(TARGETS));
        if (ui.profile!=null) {
            for (String group:ui.profile.groups.keySet()) targets.add("GROUP:"+group);
            for (String node:ui.profile.protocols.keySet()) targets.add("NODE:"+node);
        }
        List<String> visible=new ArrayList<>(targets);
        LinearLayout panel=ui.column(); ui.pad(panel,18,5);
        ui.hint(panel,"当前出口  "+describe(invalid?null:ui.profile,selected));
        ui.put(panel,ui.button("查看匹配域名",false,()->{
            JSONArray domains=array(entry,"domains");
            StringBuilder list=new StringBuilder("匹配这些域名及其子域名\n");
            for (int i=0;i<domains.length();i++) list.append('\n').append(domains.optString(i));
            ui.info(name,list.toString());
        }),9);
        EditText search=ui.input(panel,"","","搜索代理组或节点",1,false);
        ListView rows=new ListView(ui.a);
        rows.setChoiceMode(ListView.CHOICE_MODE_SINGLE);
        ArrayAdapter<String> options=new ArrayAdapter<>(ui.builder().getContext(),android.R.layout.simple_list_item_single_choice);
        rows.setAdapter(options);
        panel.addView(rows,new LinearLayout.LayoutParams(MATCH_PARENT,Math.min(ui.dp(350),
                ui.a.getResources().getDisplayMetrics().heightPixels/3),1));
        // A different server may reuse a familiar display name. Require an
        // explicit re-selection instead of preselecting the replacement.
        String[] choice={invalid?null:selected};
        Runnable refresh=()->{
            String query=Ui.value(search).toLowerCase(Locale.ROOT);
            visible.clear(); rows.clearChoices(); options.setNotifyOnChange(false); options.clear();
            for (String key:targets) {
                String title=describe(ui.profile,key);
                if (!title.toLowerCase(Locale.ROOT).contains(query)) continue;
                visible.add(key); options.add(title);
            }
            options.notifyDataSetChanged();
            int active=visible.indexOf(choice[0]);
            if (active>=0) rows.setItemChecked(active,true);
            rows.setSelection(Math.max(0,active));
        };
        Ui.watch(search,s->refresh.run());
        rows.setOnItemClickListener((l,v,pos,row)->choice[0]=visible.get(pos));
        refresh.run();
        AlertDialog prompt=ui.show(ui.builder().setTitle(name+" · 选择出口").setView(panel)
                .setNegativeButton("取消",null).setPositiveButton("保存",null),true);
        prompt.getButton(-1).setOnClickListener(v->ui.off(()->{
            if (!visible.contains(choice[0])) { ui.app.toast("请重新选择出口"); return; }
            if (ui.profile!=ui.app.profile || !policy.toString().equals(object(ui.app.state,"policy").toString())) {
                prompt.dismiss(); ui.app.toast("订阅或设置已变更，请重试"); return;
            }
            Object binding;
            try { binding=bind(ui.profile,choice[0]); }
            catch (IllegalArgumentException invalidTarget) { ui.app.toast(message(invalidTarget)); return; }
            String note=name+" → "+describe(ui.profile,choice[0])+
                    (ConnectionPolicy.mode(ui.state).equals("rule")?"":"\n当前模式保持不变，切换到规则模式后生效。");
            ui.confirm("保存服务分流",note,"确认",()->{
                ui.app.saveService(ui.profile,policy,id,binding);
                prompt.dismiss();
            });
        }));
    }
}
