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
        show(details,true);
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
