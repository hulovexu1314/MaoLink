package io.maolink.app;

import android.os.SystemClock;
import android.view.*;
import android.widget.*;
import org.json.*;
import java.util.*;
import static android.view.ViewGroup.LayoutParams.*;
import static io.maolink.app.Util.*;

final class Connections extends Ui {
    private final List<JSONObject> rows=new ArrayList<>();
    private final Adapter adapter=new Adapter();
    private TextView count;
    private long last;
    private LinearLayout stopped;
    Connections(MainActivity a) { super(a); }
    @Override void build() {
        if (app.status!=App.ON) {
            page();
            empty("Activity","暂无实时连接","开启 VPN 或本地端口后，经过内核的连接会出现在这里。",profile==null?"添加订阅":"前往概览",
                    ()->a.tab(profile==null?MainActivity.SUBS:MainActivity.HOME));
            return;
        }
        LinearLayout top=column(); top.setPadding(dp(15),0,dp(15),0);
        put(frame,top,0);
        EditText filter=input(top,"",a.flows,"搜索域名、地址、节点或规则",1,false);
        watch(filter,value->{a.flows=value;refresh();});
        put(top,segments(new String[]{"全部","代理","直连","TCP","UDP"},a.flowFilter,k->{a.flowFilter=k; a.changed();}),10);
        LinearLayout r=actions(top,2);
        count=one("",13,p.muted,false); fill(r,count);
        TextView close=one(t("关闭全部"),13,p.red,false); pad(close,7,12);
        click(close,()->confirm("关闭全部","将关闭全部实时连接，包括筛选之外的连接。内核会继续运行。","关闭全部",()->app.disconnect("")));
        add(r,close,WRAP_CONTENT,44);
        stopped=column(); pad(stopped,15,14); put(frame,stopped,0);
        LinearLayout card=card(stopped,0,20,30);
        add(card,center("暂无匹配的连接",15,p.muted,false),MATCH_PARENT,36);
        list(adapter);
        refresh();
    }
    private void refresh() {
        JSONArray snapshot=app.traffic.connections;
        String q=a.flows.trim().toLowerCase(Locale.ROOT);
        rows.clear();
        for (int i=0;i<snapshot.length();i++) {
            JSONObject item=snapshot.optJSONObject(i);
            if (item==null) continue;
            JSONObject meta=object(item,"metadata");
            String network=meta.optString("network"), route=Traffic.route(item);
            boolean direct=route.equals("DIRECT");
            if (a.flowFilter==1 && direct || a.flowFilter==2 && !direct ||
                    a.flowFilter==3 && !network.equalsIgnoreCase("tcp") || a.flowFilter==4 && !network.equalsIgnoreCase("udp")) continue;
            if (!q.isEmpty() && !(Traffic.host(item)+" "+meta.optString("destinationIP")+" "+
                    array(item,"chains")+" "+item.optString("rule")+" "+item.optString("rulePayload")).toLowerCase(Locale.ROOT).contains(q)) continue;
            rows.add(item);
        }
        rows.sort(Comparator.comparingLong((JSONObject row)->row.optLong("download")+row.optLong("upload"))
                .reversed().thenComparing(row->row.optString("id")));
        count.setText(rows.size()+" / "+snapshot.length()+"  "+t("实时连接"));
        stopped.setVisibility(rows.isEmpty()?View.VISIBLE:View.GONE);
        adapter.notifyDataSetChanged();
        last=SystemClock.elapsedRealtime();
    }
    @Override void tick() { if (list!=null && SystemClock.elapsedRealtime()-last>(p.light?2500:500)) refresh(); }
    private static String ruleText(JSONObject item) {
        return (item.optString("rule")+" "+item.optString("rulePayload")).trim();
    }
    private void showRow(JSONObject item) {
        JSONObject meta=object(item,"metadata");
        String rule=ruleText(item), id=item.optString("id");
        String info="目标  "+meta.optString("destinationIP","—")+":"+meta.optString("destinationPort")+
                "\n\n网络  "+meta.optString("network")+"   ·   "+meta.optString("type")+
                (rule.isEmpty()?"":"\n\n规则  "+rule)+
                "\n\n链路  "+chain(item);
        android.app.AlertDialog.Builder details=builder().setTitle(Traffic.host(item))
                .setMessage(info).setNegativeButton(t("返回"),null);
        if (!id.isEmpty()) details.setPositiveButton(t("关闭连接"),(d,k)->app.disconnect(id));
        details.setNeutralButton(t("创建规则"),(d,k)->createRule(meta));
        show(details,true);
    }
    private void createRule(JSONObject meta) {
        String host=Util.text(meta,"host","sniffHost"), ip=Util.text(meta,"destinationIP");
        if (ip.isEmpty() && (host.indexOf(':')>=0 || host.matches("[0-9.]+"))) ip=host;
        List<String> matches=new ArrayList<>(), types=new ArrayList<>(), values=new ArrayList<>();
        if (host.length()<=253 && host.matches("[\\p{L}\\p{M}\\p{N}._-]+") && !host.matches("[0-9.]+")) {
            types.add("DOMAIN"); values.add(host); matches.add("完整域名 · "+host);
            types.add("DOMAIN-SUFFIX"); values.add(host); matches.add("域名及子域名 · "+host);
        }
        if (ip.length()<=45 && (ip.matches("[0-9]{1,3}(\\.[0-9]{1,3}){3}") ||
                ip.indexOf(':')>=0 && ip.matches("[0-9A-Fa-f:.]+"))) {
            types.add("IP-CIDR"); values.add(ip); matches.add("单个 IP · "+ip);
        }
        if (matches.isEmpty()) { app.toast("此连接没有可用的域名或 IP"); return; }
        String[] titles={"代理","直连","拒绝","落地代理"};
        String[] targets={"PROXY","DIRECT","REJECT","LANDING"};
        menu("匹配范围",matches.toArray(new String[0]),-1,k->menu("分流目标",titles,-1,target->{
            JSONObject entry=obj("type",types.get(k),"value",values.get(k),"target",targets[target],"enabled",true);
            JSONObject previous=object(app.state,"policy");
            String detail=matches.get(k)+" → "+titles[target]+"\n将添加到自定义规则首位，当前连接不变。重连后在规则模式下生效。";
            if (!previous.optBoolean("rulesEnabled") && array(previous,"rules").length()>0)
                detail+="\n将同时打开自定义规则开关，已有的启用项也将生效。";
            confirm("确认创建规则",detail,"保存",()->saveRule(previous,entry));
        }));
    }
    private void saveRule(JSONObject previous,JSONObject entry) {
        app.task(()->{
            if (app.status!=App.ON || app.statusRevision!=revision)
                throw new IllegalArgumentException("连接状态已变更，请重新选择连接");
            if (app.profile!=profile || profile==null || !object(app.state,"policy").toString().equals(previous.toString()))
                throw new IllegalArgumentException("订阅或规则已变更，请重试");
            JSONObject current=Native.policy(previous);
            JSONObject normalized=Native.policy(obj("rules",new JSONArray().put(entry)));
            JSONObject rule=array(normalized,"rules").getJSONObject(0);
            JSONArray old=array(current,"rules"), updated=new JSONArray().put(rule);
            for (int i=0;i<old.length();i++) {
                JSONObject other=old.getJSONObject(i);
                if (other.optString("type").equals(rule.optString("type")) &&
                        other.optString("value").equals(rule.optString("value")))
                    throw new IllegalArgumentException("该匹配条件已有规则，请在设置管理中编辑");
                updated.put(other);
            }
            JSONObject policy=Native.policy(set(current,"rulesEnabled",true,"rules",updated));
            JSONObject next=set(copy(app.state),"policy",policy);
            // Validate in an isolated process. The live VPN and its routes stay intact.
            new Core(app,profile,next,Profile.active(next),false,true).validate();
            app.commit(next);
            app.log(1,"已从实时连接添加规则");
        },()->app.toast("规则已保存，重连后在规则模式下生效"));
    }
    private final class Cell {
        final LinearLayout outer=column(), inside=column(), info=row();
        final TextView name=one("",14.5f,p.ink,true), route=one("",12,p.muted,false),
                proto=pill("TCP",p.accent), down=one("",12,p.good,false), up=one("",12,p.accent,false);
        Cell() {
            pad(inside,14,12); inside.setBackground(panel()); put(outer,inside,0); space(outer,9);
            put(inside,info,0); fill(info,name); space(info,9); add(info,proto,WRAP_CONTENT,WRAP_CONTENT);
            put(inside,route,5); LinearLayout rates=actions(inside,9); fill(rates,down); fill(rates,up);
            outer.setTag(this);
        }
        void bind(JSONObject entry) {
            JSONObject meta=object(entry,"metadata");
            name.setText(Traffic.host(entry));
            proto.setText(meta.optString("network").toUpperCase(Locale.ROOT));
            String rule=ruleText(entry);
            route.setText(Traffic.route(entry)+(rule.isEmpty()?"":"  ·  "+rule));
            down.setText("↓  "+fmt(entry.optLong("download")));
            up.setText("↑  "+fmt(entry.optLong("upload")));
            inside.setOnClickListener(v->showRow(entry));
        }
    }
    private final class Adapter extends BaseAdapter {
        public int getCount(){return rows.size();}
        public Object getItem(int index){return rows.get(index);}
        public long getItemId(int index){return index;}
        public View getView(int i,View reusable,ViewGroup owner) {
            Cell cell=reusable==null?new Cell():(Cell)reusable.getTag();
            cell.bind(rows.get(i)); return cell.outer;
        }
    }
    private static String chain(JSONObject item) {
        JSONArray nodes=array(item,"chains");
        StringBuilder result=new StringBuilder();
        for (int i=nodes.length()-1;i>=0;i--) {
            if (result.length()!=0) result.append(" → ");
            result.append(nodes.optString(i));
        }
        return result.toString();
    }
}
