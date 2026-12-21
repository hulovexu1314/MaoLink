package io.maolink.app;

import android.text.Html;
import android.view.*;
import android.widget.*;
import org.json.*;
import java.util.*;
import java.util.function.Consumer;
import static io.maolink.app.Util.*;
import static android.view.ViewGroup.LayoutParams.*;

final class Services extends Ui {
    private static final String[] ROUTES={"notice","plans","orders","invites"};
    private static final String[] TITLES={"公告","套餐","订单","邀请"};
    private JSONObject account;
    private TextView status;
    private LinearLayout output;
    private boolean busy;
    Services(MainActivity a){super(a);}
    static String time(String raw) {
        if (raw.matches("[1-9][0-9]{9}([0-9]{3})?")) return date("yyyy-MM-dd HH:mm",Long.parseLong(raw)*(raw.length()==10?1000:1));
        return raw.isEmpty()?"—":raw;
    }
    static String quantity(String v) { return v.matches("[0-9]{7,18}")?fmt(Long.parseLong(v)):v.isEmpty()?"—":v; }
    @Override void build() {
        page();
        account=Profile.entry(state,a.expanded);
        if (account==null || !Subscriptions.account(account)) {
            empty("Cat","请先登录","使用猫猫云账号后可以管理设备和查看服务信息。","返回订阅",a::back);
            return;
        }
        if (!a.detail.equals("我的设备")) {
            put(body,segments(TITLES,index(ROUTES,a.servicePage),k->{a.servicePage=ROUTES[k]; a.draw(0);}),7);
        }
        LinearLayout head=actions(body,6);
        status=one("正在读取…",13,p.muted,false); fill(head,status);
        add(head,action("RefreshCw","刷新",this::load),45,45);
        output=column(); put(body,output,0);
        load();
    }
    private void load() {
        request(a.servicePage,"",doc->{
            output.removeAllViews();
            JSONObject data=Account.data(doc);
            JSONArray list=Account.rows(doc);
            String summary=list.length()==0?"暂无记录":list.length()+" 条记录";
            if (a.servicePage.equals("devices") && data.has("active_devices"))
                summary="活跃 "+Util.text(data,"active_devices")+"   ·   上限 "+Util.text(data,"max_devices");
            if (a.servicePage.equals("invites") && data.has("invite_count"))
                summary="邀请人数  "+Util.text(data,"invite_count");
            status.setText(summary);
            for (int i=0;i<Math.min(list.length(),200);i++) {
                JSONObject row=list.optJSONObject(i);
                if (row==null) continue;
                LinearLayout c=card(output,8,15,14);
                switch (a.servicePage) {
                    case "devices": device(c,row,!"0".equals(data.optString("device_manage")) && data.optBoolean("device_manage",true)); break;
                    case "plans":
                        put(c,text(Util.text(row,"name","plan_name"),16,p.ink,true),0);
                        String limit=Util.text(row,"transfer_enable","traffic");
                        if (!limit.isEmpty()) hint(c,"流量额度  "+quantity(limit));
                        content(c,row);
                        break;
                    case "orders":
                        String name=Util.text(object(row,"plan"),"name");
                        if (name.isEmpty()) name=Util.text(row,"plan_name","name");
                        put(c,text(name.isEmpty()?"套餐订单":name,16,p.ink,true),0);
                        hint(c,"订单  "+Util.text(row,"trade_no","id"));
                        hint(c,time(Util.text(row,"created_at","date"))+"   ·   状态 "+Util.text(row,"status_text","status"));
                        break;
                    case "invites":
                        String code=Util.text(row,"code","invite_code");
                        put(c,text(code.isEmpty()?"邀请记录":code,16,p.ink,true),0);
                        if (!code.isEmpty()) put(c,button("复制邀请码",false,()->a.copyText(code)),8);
                        break;
                    default:
                        put(c,text(Util.text(row,"title","name"),16,p.ink,true),0);
                        hint(c,time(Util.text(row,"created_at","date","updated_at")));
                        content(c,row);
                }
            }
        });
    }
    private void content(LinearLayout c,JSONObject row) {
        for (String key:new String[]{"content","body","description"}) {
            if (!(row.opt(key) instanceof String)) continue;
            String content=row.optString(key);
            if (content.length()>8000) content=content.substring(0,8000);
            String plain=Html.fromHtml(content,Html.FROM_HTML_MODE_COMPACT).toString().trim();
            if (!plain.isEmpty()) hint(c,plain);
            break;
        }
    }
    private void request(String route,String id,Consumer<JSONObject> done) {
        if (busy) return;
        busy=true; status.setText("正在读取…");
        app.network.execute(()->{
            try {
                JSONObject response=new Account(account).service(route,id);
                app.ui(()->{
                    busy=false;
                    if (a.screen!=this || a.isDestroyed()) return;
                    status.setText("已更新"); done.accept(response);
                });
            } catch (Exception e) {
                app.ui(()->{busy=false; if (a.screen==this) status.setText(message(e));});
            }
        });
    }
    private static boolean yes(JSONObject row,String...keys) {
        for (String k:keys) if (row.optBoolean(k) || row.optInt(k)==1) return true;
        return false;
    }
    private void device(LinearLayout c,JSONObject item,boolean manage) {
        String name=Util.text(item,"device_name","name","device_model","model");
        String id=Util.text(item,"id");
        boolean current=yes(item,"is_current","current","is_self");
        boolean online=yes(item,"online","is_online");
        LinearLayout head=actions(c,0);
        fill(head,one(name.isEmpty()?"设备":name,16,p.ink,true));
        add(head,pill(current?"本机":online?"在线":"离线",online?p.good:p.muted),WRAP_CONTENT,WRAP_CONTENT);
        hint(c,Util.text(item,"device_platform","platform")+"  "+Util.text(item,"device_os_version","os_version"));
        hint(c,"最近活动  "+time(Util.text(item,"last_seen_at","last_seen","last_active_at","last_heartbeat_at","updated_at")));
        if (id.isEmpty()) return;
        LinearLayout r=actions(c,9);
        act(r,"设备历史",false,()->request("history",id,doc->{
            StringBuilder lines=new StringBuilder(); JSONArray list=Account.rows(doc);
            for (int k=0;k<Math.min(100,list.length());k++) {
                JSONObject row=list.optJSONObject(k);
                if (row!=null) lines.append(time(Util.text(row,"created_at","last_seen_at","time")))
                        .append("  ").append(Util.text(row,"action","event","status")).append('\n');
            }
            info("设备历史",lines.length()==0?"暂无记录":lines.toString());
        }));
        if (!current && manage && item.optBoolean("can_kick",true) && item.optInt("can_kick",1)!=0)
            act(r,"移除设备",false,()->confirm("移除设备","将从账号中移除「"+name+"」，该设备可能需要重新登录。",
                    "移除",()->request("kick",id,doc->load())));
    }
}
