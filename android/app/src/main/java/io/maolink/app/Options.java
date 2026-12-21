package io.maolink.app;

import android.app.*;
import android.content.Intent;
import android.graphics.*;
import android.net.Uri;
import android.os.Build;
import android.provider.Settings;
import android.view.*;
import android.widget.*;
import java.util.*;
import org.json.*;
import static android.view.ViewGroup.LayoutParams.*;
import static io.maolink.app.Util.*;
import static io.maolink.app.Palette.*;

final class Options extends Ui {
    private static final String[] GROUPS={"外观与语言","启动与关闭","代理与分流","流量与诊断","应用"};
    private static final String[] SHORT={"外观","启动","代理","诊断","应用"};
    private static final String[] LANGUAGES={"中文","English","繁體中文","한국어","日本語","Tiếng Việt","فارسی"};
    private static final String[] THEMES={"day","night","system","auto"};
    private final TextView[] anchors=new TextView[5], heads=new TextView[5];
    private int requested=-1;
    private final JSONObject policy;
    private final String pageName;
    Options(MainActivity a,String page) { super(a); policy=object(state,"policy"); pageName=page; }
    @Override void build() {
        switch (pageName) {
            case "代理配置": proxy(); return;
            case "内核与网络": network(); return;
            case "落地代理": policies(true); return;
            case "自定义规则": policies(false); return;
            case "关于 MaoLink": about(); return;
            case "本机数据": data(); return;
        }
        LinearLayout bar=row(); pad(bar,3,3); bar.setBackground(bg(p.dark?0x8918192c:0x197185a6,12));
        add(frame,bar,MATCH_PARENT,44,0,15,2,15,1);
        for (int i=0;i<5;i++) {
            final int idx=i;
            TextView anchor=anchors[i]=center(t(SHORT[i]),13,p.muted,true);
            anchor.setContentDescription(t(GROUPS[i])); pad(anchor,2,1);
            add(bar,anchor,0,MATCH_PARENT,1,0,0,0,0);
            anchor.setOnClickListener(v -> {
                int y=Math.max(0,heads[idx].getTop()-dp(13));
                requested=idx;
                scroll.scrollTo(0,idx==0?0:y);
                highlight(idx);
            });
        }
        page();
        heads[0]=heading(body,GROUPS[0]);
        appearance();
        heads[1]=heading(body,GROUPS[1]);
        launch();
        heads[2]=heading(body,GROUPS[2]);
        LinearLayout c=card();
        link(c,"SlidersHorizontal","代理配置",endpoint(state.optInt("port",10090))+"  ·  节点测速",()->a.open("代理配置"));
        rule(c,47);
        link(c,"Cpu","内核与网络","Mihomo  ·  IPv6  ·  DNS",()->a.open("内核与网络"));
        rule(c,47);
        int selected=policy.optInt("landingIndex");
        JSONArray list=array(policy,"landings");
        JSONObject item=list.optJSONObject(selected);
        String exit=policy.optBoolean("landingEnabled") && item!=null ?
                item.optString("name").isEmpty()?item.optString("server"):item.optString("name") : t("已关闭");
        link(c,"Server","落地代理","SOCKS5  ·  "+exit,()->a.open("落地代理"));
        rule(c,47);
        link(c,"ListFilter","自定义规则",t(policy.optBoolean("rulesEnabled")?"已开启":"已关闭")+
                "  ·  "+array(policy,"rules").length()+" 条",()->a.open("自定义规则"));
        heads[3]=heading(body,GROUPS[3]);
        c=card();
        link(c,"ChartNoAxesCombined","本机流量统计","今日、近 7 天和近 30 天",()->a.open("本机流量统计"));
        rule(c,47);
        link(c,"Globe2","网站测试与 IP","直连与经内核对比、出口 IP",()->a.open("网站测试与 IP"));
        rule(c,47);
        link(c,"ScrollText","运行日志","筛选事件、导出诊断文件",()->a.open("运行日志"));
        heads[4]=heading(body,GROUPS[4]);
        c=card();
        link(c,"CircleHelp","关于 MaoLink","Android  "+VERSION,()->a.open("关于 MaoLink"));
        rule(c,47);
        link(c,"Database","本机数据","订阅与缓存管理",()->a.open("本机数据"));
        rule(c,47);
        link(c,"LogOut","退出程序","",a::exit);
        TextView footer=center("MaoLink  "+VERSION+"   ·   Android",12,p.muted,false);
        add(body,footer,MATCH_PARENT,40,0,0,6,0,0);
        scroll.setOnTouchListener((v,event)->{
            if (event.getAction()==MotionEvent.ACTION_DOWN) requested=-1;
            return false;
        });
        scroll.setOnScrollChangeListener((v,x,y,ox,oy)-> {
            int which=0;
            for (int k=1;k<5;k++) if (y+dp(23)>=heads[k].getTop()) which=k;
            if (y+scroll.getHeight()>=body.getHeight()-dp(2)) which=4;
            highlight(requested>=0?requested:which);
        });
        highlight(a.settingsGroup);
    }
    @Override void restore(int y) {
        if (!pageName.isEmpty()) { super.restore(y); return; }
        requested=a.settingsGroup;
        super.restore(y);
        scroll.post(()->{ if (a.screen==this) { highlight(a.settingsGroup); requested=-1; } });
    }
    private void highlight(int index) {
        if (a.screen==this) a.settingsGroup=index;
        for (int i=0;i<5;i++) {
            boolean selected=i==index;
            heads[i].setTextColor(selected?p.accent:p.ink);
            heads[i].setAccessibilityHeading(true);
            anchors[i].setTextColor(selected?p.accent:p.muted);
            anchors[i].setBackground(selected?bg(p.white,10):null);
            anchors[i].setSelected(selected);
        }
    }
    private void appearance() {
        LinearLayout c=card();
        LinearLayout header=item(c,"Monitor","主题模式","");
        add(header,one(t(p.dark?"黑夜":"白天"),13,p.muted,false),WRAP_CONTENT,WRAP_CONTENT);
        int mode=index(THEMES,state.optString("theme","system"));
        put(c,segments(new String[]{"白天","黑夜","跟随系统","定时"},mode,k->app.save("theme",THEMES[k])),0);
        space(c,12);
        if (mode==3) {
            rule(c,0);
            option(c,"Clock3","白天开始",clock(state.optInt("day",420)),()->pickTime(true)); rule(c,47);
            option(c,"Clock3","黑夜开始",clock(state.optInt("night",1140)),()->pickTime(false));
        }
        rule(c,0);
        toggle(c,"Sparkles","液态玻璃","半透明面板与柔和底色",p.glass,v->app.save("glass",v));
        rule(c,47);
        int color=state.optInt("accent");
        LinearLayout hue=item(c,"CircleDot","主题色","");
        View sample=new View(a); sample.setBackground(bg(Color.parseColor(ACCENTS[color]),12));
        add(hue,sample,15,15); space(hue,6);
        add(hue,one(t(COLORS[color]),13,p.ink,false),WRAP_CONTENT,WRAP_CONTENT);
        space(hue,5); add(hue,icon("ChevronDown",18,p.muted),18,18); click(hue,this::colors);
        rule(c,47);
        option(c,"Globe2","语言",LANGUAGES[a.language],()->menu("语言",LANGUAGES,a.language,k->app.save("language",k)));
    }
    private void colors() {
        LinearLayout content=column(); pad(content,16,12);
        AlertDialog dialog=show(builder().setTitle(t("主题色")).setView(content).setNegativeButton(t("取消"),null),false);
        LinearLayout r=null;
        for (int i=0;i<COLORS.length;i++) {
            final int idx=i;
            if (i%4==0) r=actions(content,8);
            LinearLayout swatch=column(); swatch.setGravity(Gravity.CENTER_HORIZONTAL);
            int hue=Color.parseColor(ACCENTS[i]);
            TextView dot=center(i==state.optInt("accent")?"✓":"",19,i==13?p.base:Color.WHITE,true);
            dot.setBackground(bg(hue,25)); add(swatch,dot,40,40);
            add(swatch,center(t(COLORS[i]),12,p.ink,false),MATCH_PARENT,23);
            click(swatch,()->{dialog.dismiss();app.save("accent",idx);});
            add(r,swatch,0,64,1,0,0,0,0);
        }
        for (int i=0;i<2;i++) fill(r,new Space(a));
    }
    private void pickTime(boolean day) {
        int min=day?state.optInt("day",420):state.optInt("night",1140);
        new TimePickerDialog(a,p.dark?android.R.style.Theme_Material_Dialog_Alert:android.R.style.Theme_Material_Light_Dialog_Alert,
                (view,h,m)->{
                    int other=day?state.optInt("night",1140):state.optInt("day",420);
                    if (h*60+m==other) app.toast("两个切换时间不能相同");
                    else app.save(day?"day":"night",h*60+m);
                },min/60,min%60,true).show();
    }
    private void launch() {
        LinearLayout c=card();
        toggle(c,"Power","打开时自动连接","仅在已有可用订阅时连接",state.optBoolean("autoConnect"),v->app.save("autoConnect",v));
        rule(c,47);
        link(c,"Shield","始终开启 VPN","在系统 VPN 设置中管理开机连接",()->{
            try { a.startActivity(new Intent(Settings.ACTION_VPN_SETTINGS)); }
            catch (Exception ignored) { info("始终开启 VPN","在系统设置中打开网络与互联网 → VPN，点 MaoLink 旁边的设置。"); }
        });
        rule(c,47);
        toggle(c,"RefreshCcw","异常退出后重连","内核意外停止时自动重试",state.optBoolean("recover",true),v->app.save("recover",v));
        rule(c,47);
        String[] choices={"后台运行","断开并退出"};
        int selected=state.optString("close").equals("disconnect")?1:0;
        option(c,"LogOut","返回键行为",t(choices[selected]),()->menu("从概览页返回",choices,selected,
                k->app.save("close",k==0?"background":"disconnect")));
        if (Build.VERSION.SDK_INT>=34) {
            rule(c,47);
            toggle(c,"ArrowLeft","预测性返回手势动画",t("从屏幕边缘滑动，预览上一页"),
                    state.optBoolean("predictiveBack",true),v->app.save("predictiveBack",v));
        }
        rule(c,47);
        toggle(c,"Zap","轻量模式","减少背景绘制与列表刷新",p.light,v->app.save("lightweight",v));
    }
    private void proxy() {
        page();
        int port=state.optInt("port",10090);
        heading(body,"本地代理");
        LinearLayout c=card();
        option(c,"Cable","本地代理端口",String.valueOf(port),()->off(()->edit("本地代理端口",String.valueOf(port),"10090",
                "HTTP 和 SOCKS5 共用回环地址，可设置 1024 至 65535。",v->app.edit(true,null,"port",port(v,1024)))));
        rule(c,47);
        link(c,"Copy","复制地址",endpoint(port),()->a.copyText(endpoint(port)));
        rule(c,47);
        boolean terminal=state.optBoolean("terminalEnabled");
        toggle(c,"FileCode2","终端代理","在概览显示本地地址，复制命令后在终端执行",terminal,
                on->app.save("terminalEnabled",on));
        rule(c,47);
        link(c,"Copy",terminal?"复制 Bash 命令":"复制清除命令","仅影响执行命令的终端会话",
                ()->a.copyText(terminal?"export http_proxy=http://"+endpoint(port)+" https_proxy=http://"+endpoint(port)
                        :"unset http_proxy https_proxy"));
        heading(body,"节点测速");
        c=card();
        toggle(c,"Timer","统一延迟","使用相同方式测量握手与响应",state.optBoolean("unified",true),
                on->off(()->app.edit(true,null,"unified",on)));
        rule(c,47);
        String[] values={"1","2","3","4","5","6"};
        option(c,"Gauge","批量测速并发",String.valueOf(state.optInt("parallel",3)),()->menu("批量测速并发",values,
                state.optInt("parallel",3)-1,k->app.save("parallel",k+1)));
        rule(c,47);
        link(c,"Activity","节点测速","在节点页单独或批量发起",()->a.tab(MainActivity.NODES));
        hint(body,"测速会通过对应节点请求 www.gstatic.com/generate_204。手动测速不会自动开启系统 VPN。");
    }
    private void network() {
        page(); heading(body,"内核");
        LinearLayout c=card();
        item(c,"Cpu","Mihomo",ENGINE+"  ·  随安装包更新");
        rule(c,47);
        toggle(c,"Shield","允许直连回退","默认关闭，系统阻止未经过 VPN 的连接",state.optBoolean("allowDirectFallback",false),on->off(()->{
            if (on) confirm("允许直连回退","VPN 失效时可能直接访问网站并暴露本地公网 IP。系统 VPN 锁定也需手动关闭。","允许",()->app.edit(true,null,"allowDirectFallback",true));
            else app.edit(true,null,"allowDirectFallback",false);
        }));
        rule(c,47);
        link(c,"Shield","系统 VPN 防泄漏","开启始终开启 VPN 和阻止无 VPN 的连接",()->{
            try { a.startActivity(new Intent(Settings.ACTION_VPN_SETTINGS)); }
            catch (Exception ignored) { info("系统 VPN 防泄漏","在系统设置中打开网络与互联网 → VPN，点 MaoLink 旁边的设置。"); }
        });
        hint(body,"严格保护需要 Android 10 或更新版本，并由 Android 系统锁定 VPN。主动断开后系统仍会阻止联网，直至关闭系统锁定或恢复 VPN。");
        rule(c,47);
        toggle(c,"Network","IPv6","在隧道和内核 DNS 中启用 IPv6",state.optBoolean("ipv6"),on->off(()->app.edit(true,null,"ipv6",on)));
        heading(body,"DNS");
        c=card();
        toggle(c,"Router","DNS 覆写","停用时使用系统网络 DNS",state.optBoolean("dnsOverride"),on->off(()->app.edit(true,null,"dnsOverride",on)));
        rule(c,47);
        link(c,"Globe2","常规 DNS",state.optString("dns").isEmpty()?"system":state.optString("dns"),()->dns(false));
        rule(c,47);
        link(c,"Server","节点 DNS",state.optString("nodeDns").isEmpty()?"沿用订阅解析配置":state.optString("nodeDns"),()->dns(true));
        hint(body,"节点 DNS 只负责解析代理服务器域名。连接时更改网络选项需要先断开。");
    }
    private void dns(boolean node) {
        off(()->{
            String key=node?"nodeDns":"dns";
            LinearLayout fields=column();
            hint(fields,"每行一个 IP、system、HTTPS 或 TLS 地址，最多 8 个。留空恢复默认。");
            EditText field=input(fields,"",state.optString(key),"system",3,false);
            form(node?"节点 DNS":"常规 DNS",fields,"保存",false,()->{
                String v=value(field);
                Core.servers(v,new JSONArray().put("1.1.1.1"));
                app.edit(true,null,key,v);
            });
        });
    }
    private static final String[] TYPES={"DOMAIN-SUFFIX","DOMAIN","DOMAIN-KEYWORD","IP-CIDR"};
    private static final String[] MATCH={"域名后缀","完整域名","域名关键词","IP 网段"};
    private static final String[] TARGET={"PROXY","DIRECT","REJECT","LANDING"};
    private static final String[] DEST={"代理","直连","拒绝","落地代理"};
    private void store(JSONObject next) {
        off(()->app.edit(true,null,"policy",next));
    }
    private void policies(boolean landing) {
        page();
        String key=landing?"landings":"rules", enable=landing?"landingEnabled":"rulesEnabled";
        JSONArray items=array(policy,key);
        LinearLayout top=card();
        toggle(top,landing?"Server":"ListFilter",landing?"启用落地代理":"启用自定义规则",
                landing?"先走入口节点，再走选中的 SOCKS5 出口":"规则模式下优先按列表顺序匹配",
                policy.optBoolean(enable),on->store(set(copy(policy),enable,on)));
        rule(top,0);
        LinearLayout actions=actions(top,10);
        act(actions,landing?"添加落地代理":"添加规则",true,()->off(()->editPolicy(landing,-1)));
        if (landing && policy.optBoolean(enable)) act(actions,"测试出口",false,()->{
            Core c=app.core;
            if (c==null || c.landing.isEmpty()) { app.toast("请先连接并启用落地代理"); return; }
            app.toast("正在测试出口…");
            app.network.execute(()->{
                int ms=c.delay(c.landing);
                app.toast(ms>0?"出口延迟 "+ms+" ms":"出口未响应");
            });
        });
        space(top,8);
        hint(body,landing ? "最多 20 个出口，仅在本机加密保存。" : "最多 200 条。向上移动可提高优先级，不改写订阅文件。");
        for (int i=0;i<items.length();i++) {
            final int pos=i;
            JSONObject item=items.optJSONObject(i);
            boolean chosen=policy.optInt("landingIndex")==pos;
            LinearLayout c=card();
            if (landing) {
                String label=item.optString("name");
                String address=item.optString("server")+":"+item.optInt("port");
                LinearLayout row=dataItem(c,"Server",label.isEmpty()?address:label,label.isEmpty()?"SOCKS5":address);
                add(row,pill(chosen?"已选择":"选择",chosen?p.good:p.accent),WRAP_CONTENT,WRAP_CONTENT);
                click(row,()->store(set(copy(policy),"landingIndex",pos)));
            } else {
                String detail=MATCH[index(TYPES,item.optString("type"))]+"  →  "+DEST[index(TARGET,item.optString("target"))];
                toggle(c,"",(pos+1)+".  "+item.optString("value"),detail,item.optBoolean("enabled",true),v->{
                    JSONObject next=copy(policy); set(array(next,key).optJSONObject(pos),"enabled",v); store(next);
                });
            }
            rule(c,0);
            LinearLayout r=actions(c,3);
            if (!landing && pos>0) add(r,action("ArrowUp","上移",()->move(pos,pos-1)),43,44);
            if (!landing && pos+1<items.length()) add(r,action("ArrowDown","下移",()->move(pos,pos+1)),43,44);
            fill(r,new Space(a));
            add(r,action("Settings2","编辑",()->off(()->editPolicy(landing,pos))),44,44);
            add(r,action("Trash2","删除",()->off(()->confirm("确认删除","仅移除本机保存的这一项。","删除",()->{
                JSONObject next=copy(policy);
                JSONArray list=array(next,key); list.remove(pos);
                if (list.length()==0) set(next,enable,false);
                if (landing) {
                    int selected=next.optInt("landingIndex");
                    if (pos==selected) set(next,enable,false);
                    set(next,"landingIndex",Math.max(0,selected-(pos<=selected?1:0)));
                }
                store(next);
            }))),44,44);
        }
    }
    private void move(int from,int to) {
        JSONObject next=copy(policy); JSONArray items=array(next,"rules");
        try { Object row=items.get(from); items.put(from,items.get(to)); items.put(to,row); }
        catch (JSONException bad) { return; }
        store(next);
    }
    private void editPolicy(boolean landing,int index) {
        JSONObject next=copy(policy);
        String key=landing?"landings":"rules";
        JSONArray items=array(next,key); set(next,key,items);
        JSONObject old=index<0?obj():items.optJSONObject(index);
        LinearLayout fields=column();
        if (landing) {
            EditText name=input(fields,"名称",old.optString("name"),"可选",1,false);
            EditText host=input(fields,"服务器",old.optString("server"),"域名或 IP 地址",1,false);
            EditText port=number(fields,"端口",old.optInt("port",1080));
            EditText user=input(fields,"用户名",old.optString("username"),"可选",1,false);
            EditText pass=input(fields,"密码",old.optString("password"),"可选",1,true);
            form("落地代理",fields,"保存",true,()->{
                JSONObject value=obj("name",safeName(value(name)),"server",value(host),"port",port(value(port),1),
                        "username",value(user),"password",pass.getText().toString());
                if (index<0) items.put(value); else items.put(index,value);
                store(Native.policy(next));
            });
        } else {
            int[] selected={index(TYPES,old.optString("type")),index(TARGET,old.optString("target"))};
            hint(fields,"匹配类型");
            TextView type=button(MATCH[selected[0]]+"  ﹀",false,null);
            click(type,()->menu("匹配类型",MATCH,selected[0],k->{selected[0]=k; type.setText(MATCH[k]+"  ﹀");}));
            put(fields,type,6);
            EditText value=input(fields,"匹配内容",old.optString("value"),"example.com",1,false);
            hint(fields,"分流目标");
            TextView target=button(DEST[selected[1]]+"  ﹀",false,null);
            click(target,()->menu("分流目标",DEST,selected[1],k->{selected[1]=k;target.setText(DEST[k]+"  ﹀");}));
            put(fields,target,6);
            form("自定义规则",fields,"保存",false,()->{
                JSONObject rule=obj("type",TYPES[selected[0]],"value",value(value),"target",TARGET[selected[1]],
                        "enabled",old.optBoolean("enabled",true));
                if (index<0) items.put(rule); else items.put(index,rule);
                store(Native.policy(next));
            });
        }
    }
    private void about() {
        page();
        LinearLayout hero=card(body,10,18,23); hero.setGravity(Gravity.CENTER_HORIZONTAL);
        add(hero,icon("brand",62,0),62,62);
        add(hero,center("MaoLink",22,p.ink,true),MATCH_PARENT,37,0,0,8,0,0);
        add(hero,center("Android  "+VERSION+"   ·   第三方客户端",13,p.muted,false),MATCH_PARENT,24);
        LinearLayout c=card();
        link(c,"ExternalLink","作者","DSQH（淡水千痕） · bilibili",()->{
            try { a.startActivity(new Intent(Intent.ACTION_VIEW,Uri.parse("https://space.bilibili.com/247027649"))); }
            catch (Exception e) { app.toast("未找到浏览器"); }
        });
        rule(c,47);
        link(c,"BookOpen","开源许可","Mihomo "+ENGINE+"  ·  Qt Core 6.10.2",()->{
            try {
                String[] files=a.getAssets().list("licenses");
                if (files==null) return;
                menu("开源许可",files,-1,k->{
                    try { info(files[k],str(asset(a,"licenses/"+files[k]))); }
                    catch (Exception ex) { app.toast("许可文件读取失败"); }
                });
            } catch (Exception ex) { app.toast("许可文件读取失败"); }
        });
        hint(body,"订阅、节点凭据与统计保存在本机。网站测试、测速、同步和 IP 查询会向相应的服务发起网络请求。");
    }
    private void data() {
        page();
        LinearLayout c=card();
        link(c,"Cloud","订阅管理",array(state,"subscriptions").length()+" 份  ·  本机加密保存",()->a.tab(MainActivity.SUBS));
        rule(c,47);
        link(c,"Trash2","清除流量记录","清除本机历史与排行，保留订阅",()->confirm("清除流量记录","清除后无法恢复。","清除",()->
                app.task(()->app.traffic.clear(app.vault,false),()->app.toast("已清除记录"))));
        rule(c,47);
        link(c,"Smartphone","系统应用信息","通知、权限与存储",()->{
            try { a.startActivity(new Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS,Uri.parse("package:"+a.getPackageName()))); }
            catch (Exception ignored) { app.toast("请从手机系统设置进入应用信息"); }
        });
        hint(body,"密钥由 Android Keystore 管理。卸载应用或在系统中清除数据将失去本机配置。导出文件由你选择保存位置。");
    }
}
