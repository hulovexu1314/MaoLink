package io.maolink.app;

import android.app.AlertDialog;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.content.pm.ResolveInfo;
import android.os.Build;
import android.view.View;
import android.view.ViewGroup;
import android.widget.*;
import java.util.*;
import org.json.JSONArray;
import org.json.JSONObject;
import static android.view.ViewGroup.LayoutParams.*;
import static io.maolink.app.Util.*;

/** Show launchable applications only. All selection and lookup stay on the device. */
final class AppRouting {
    private static final String[] MODES={"all","include","exclude"};
    private static final String[] TITLES={"全部应用","仅选中应用","排除选中应用"};
    private final Ui ui;
    private final Set<String> selected=new LinkedHashSet<>();
    private final List<String> shown=new ArrayList<>();
    private final Map<String,String> labels=new LinkedHashMap<>();
    private final Set<String> missing=new HashSet<>();
    private final Rows rows=new Rows();
    private int mode;
    private String query="";
    private boolean onlySelected;
    private TextView counter;

    static String summary(JSONObject state) {
        int mode=Arrays.asList(MODES).indexOf(state.optString("applicationMode","all"));
        if (mode<0) return "设置无效，请重新选择";
        return TITLES[mode]+(mode==0?"":" · "+array(state,"applicationPackages").length()+" 个");
    }
    AppRouting(Ui ui) {
        this.ui=ui;
        mode=Arrays.asList(MODES).indexOf(ui.state.optString("applicationMode","all"));
        JSONArray stored=array(ui.state,"applicationPackages");
        for (int i=0;i<stored.length();i++) selected.add(stored.optString(i));
    }
    static Map<String,ResolveInfo> launchable(PackageManager pm,int ownUid) {
        Intent intent=new Intent(Intent.ACTION_MAIN).addCategory(Intent.CATEGORY_LAUNCHER);
        Map<String,ResolveInfo> result=new LinkedHashMap<>();
        for (ResolveInfo info:pm.queryIntentActivities(intent,0)) {
            if (info.activityInfo==null || info.activityInfo.applicationInfo==null ||
                    !info.activityInfo.enabled || !info.activityInfo.applicationInfo.enabled ||
                    info.activityInfo.applicationInfo.uid==ownUid) continue;
            result.put(info.activityInfo.packageName,info);
        }
        return result;
    }
    void open() {
        if (ConnectionPolicy.strict(ui.state) || Build.VERSION.SDK_INT<29 || !ConnectionPolicy.vpn(ui.state)) {
            if (mode!=0)
                ui.confirm("恢复全部应用","当前模式无法按应用代理。保留已选列表并恢复全部应用？",
                        "恢复",()->ui.app.edit(true,null,"applicationMode","all"));
            else ui.info("按应用代理","此功能需要 Android 10 及以上和 VPN 模式。严格保护和系统 VPN 锁定要求接管全部应用。");
            return;
        }
        ui.app.network.execute(()->{
            try {
                PackageManager pm=ui.a.getPackageManager();
                for (ResolveInfo info:launchable(pm,ui.a.getApplicationInfo().uid).values()) {
                    String name=info.activityInfo.packageName;
                    labels.put(name,info.activityInfo.applicationInfo.loadLabel(pm).toString());
                }
                for (String name:selected) if (!labels.containsKey(name)) {
                    labels.put(name,"找不到此应用，请取消选择");
                    missing.add(name);
                }
                ui.app.ui(()->{
                    if (ui.a.screen==ui && !ui.a.isFinishing() && !ui.a.isDestroyed())
                        ui.off(this::display);
                });
            } catch (RuntimeException ex) { ui.app.toast("无法读取可启动应用列表，请重试"); }
        });
    }
    private void display() {
        LinearLayout panel=ui.column();
        ui.pad(panel,16,8);
        RadioGroup choices=new RadioGroup(ui.a);
        for (int i=0;i<TITLES.length;i++) {
            RadioButton radio=new RadioButton(ui.a);
            radio.setId(View.generateViewId());
            radio.setText(TITLES[i]); radio.setTextColor(ui.p.ink);
            choices.addView(radio,MATCH_PARENT,ui.dp(38));
            if (mode==i) choices.check(radio.getId());
        }
        ui.put(panel,choices,0);
        choices.setOnCheckedChangeListener((g,id)->mode=g.indexOfChild(g.findViewById(id)));
        LinearLayout top=ui.actions(panel,4);
        counter=ui.one("",13,ui.p.ink,true); ui.fill(top,counter);
        CheckBox filter=new CheckBox(ui.a);
        filter.setText("仅看已选"); filter.setTextColor(ui.p.ink);
        filter.setOnCheckedChangeListener((b,on)->{onlySelected=on;refresh();});
        ui.add(top,filter,WRAP_CONTENT,39);
        EditText search=ui.input(panel,"","","搜索应用名或包名",1,false);
        Ui.watch(search,s->{query=s.trim().toLowerCase(Locale.ROOT);refresh();});
        ListView list=new ListView(ui.a);
        list.setDivider(null);
        list.setAdapter(rows);
        int height=ui.a.getResources().getDisplayMetrics().heightPixels;
        panel.addView(list,new LinearLayout.LayoutParams(MATCH_PARENT,Math.min(ui.dp(350),height/3),1));
        refresh();
        AlertDialog dialog=ui.show(ui.builder().setTitle("按应用代理").setView(panel)
                .setNegativeButton("取消",null).setPositiveButton("保存",null),true);
        dialog.getButton(-1).setOnClickListener(v->save(dialog));
    }
    private void refresh() {
        shown.clear();
        for (String name:labels.keySet()) {
            if (onlySelected && !selected.contains(name)) continue;
            if ((name+" "+labels.get(name)).toLowerCase(Locale.ROOT).contains(query)) shown.add(name);
        }
        shown.sort(Comparator.comparing((String name)->!missing.contains(name))
                .thenComparing(name->!selected.contains(name)).thenComparing(labels::get,String.CASE_INSENSITIVE_ORDER));
        counter.setText("已选 "+selected.size()+" · 显示 "+shown.size());
        rows.notifyDataSetChanged();
    }
    private void save(AlertDialog dialog) {
        if (mode<0 || mode>=MODES.length) { ui.app.toast("请选择按应用代理模式"); return; }
        if (mode!=0 && !Collections.disjoint(missing,selected)) {
            ui.app.toast("请取消选择列表顶部失效的应用"); return;
        }
        JSONArray packages=new JSONArray(selected);
        JSONObject next=set(copy(ui.app.state),"applicationMode",MODES[mode],"applicationPackages",packages);
        try { ConnectionPolicy.applications(next,ui.a.getPackageName(),Build.VERSION.SDK_INT,
                ConnectionPolicy.vpn(next),false); }
        catch (IllegalArgumentException bad) { ui.app.toast(message(bad)); return; }
        String description=mode==0?"所有应用均由 VPN 接管。":
                (mode==1?"仅选中的 "+selected.size()+" 个应用交给 VPN，其他应用可能直连。":
                        "选中的 "+selected.size()+" 个应用绕过 VPN，可能直接联网。")+
                "\n共享系统身份的应用会一起生效。系统 VPN 锁定时会停止连接，需恢复全部应用。";
        ui.confirm(TITLES[mode],description,"确认保存",()->ui.off(()->{
            ui.app.edit(true,null,"applicationMode",MODES[mode],"applicationPackages",packages);
            dialog.dismiss();
        }));
    }
    private final class Rows extends BaseAdapter {
        @Override public int getCount() { return shown.size(); }
        @Override public String getItem(int i) { return shown.get(i); }
        @Override public long getItemId(int i) { return i; }
        @Override public View getView(int i,View reuse,ViewGroup parent) {
            CheckBox box=reuse==null?new CheckBox(ui.a):(CheckBox)reuse;
            String name=getItem(i);
            box.setText(labels.get(name)+"\n"+name);
            box.setTextSize(13);
            box.setTextColor(missing.contains(name)?ui.p.red:ui.p.ink);
            box.setMinHeight(ui.dp(55));
            box.setChecked(selected.contains(name));
            box.setOnClickListener(v->{
                if (box.isChecked()) selected.add(name); else selected.remove(name);
                if (onlySelected) refresh();
                else counter.setText("已选 "+selected.size()+" · 显示 "+shown.size());
            });
            return box;
        }
    }
}
