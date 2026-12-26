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
    private static final String[] GROUPS={"网络与保护","本地代理","分流","外观与语言","流量与测试","应用与数据"};
    private static final String[] SHORT={"网络","代理","分流","常规","工具","应用"};
    private static final String[] LANGUAGES={"中文","English","繁體中文","한국어","日本語","Tiếng Việt","فارسی"};
    private static final String[] THEMES={"day","night","system","auto"};
    private final TextView[] anchors=new TextView[GROUPS.length], heads=new TextView[GROUPS.length];
    private int requested=-1;
    private String displayedVpnStatus;
    private final JSONObject policy;
    Options(MainActivity a) { super(a); policy=object(state,"policy"); }
    @Override void build() {
        LinearLayout bar=row(); pad(bar,3,3); bar.setBackground(bg(p.dark?0x8918192c:0x197185a6,12));
        add(frame,bar,MATCH_PARENT,44,0,15,2,15,1);
        for (int i=0;i<heads.length;i++) {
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
        network();
        heads[1]=heading(body,GROUPS[1]);
        proxy();
        heading(body,"落地代理");
        policies(true);
        heads[2]=heading(body,GROUPS[2]);
        link(card(),"Smartphone","按应用代理",AppRouting.summary(state)+" · VPN 模式",()->off(()->new AppRouting(this).open()));
        ServiceRouting.render(this,policy);
        heading(body,"自定义规则");
        policies(false);
        heads[3]=heading(body,GROUPS[3]);
        appearance();
        heading(body,"启动与关闭");
        launch();
        heads[4]=heading(body,GROUPS[4]);
        tools();
        heads[5]=heading(body,GROUPS[5]);
        data();
        heading(body,"关于 MaoLink");
        about();
        developer();
        link(card(),"LogOut","退出程序","",a::exit);
        space(body,8);
        scroll.setOnTouchListener((v,event)->{
            if (event.getAction()==MotionEvent.ACTION_DOWN) requested=-1;
            return false;
        });
        scroll.setOnScrollChangeListener((v,x,y,ox,oy)-> {
            int which=0;
            for (int k=1;k<heads.length;k++) if (y+dp(23)>=heads[k].getTop()) which=k;
            if (y+scroll.getHeight()>=body.getHeight()-dp(2)) which=heads.length-1;
            highlight(requested>=0?requested:which);
        });
        highlight(a.settingsGroup);
    }
    @Override void restore(int y) {
        requested=a.settingsGroup;
        super.restore(y);
        scroll.post(()->{ requested=-1; if (a.screen==this) highlight(a.settingsGroup); });
    }
    private void highlight(int index) {
        if (a.screen==this) a.settingsGroup=index;
        for (int i=0;i<heads.length;i++) {
            boolean selected=i==index;
            heads[i].setTextColor(selected?p.accent:p.ink);
            heads[i].setAccessibilityHeading(true);
            anchors[i].setTextColor(selected?p.accent:p.muted);
            anchors[i].setBackground(selected?bg(p.white,10):null);
            anchors[i].setSelected(selected);
        }
    }
    private void tools() {
        LinearLayout c=card();
        link(c,"Activity",Checkup.TITLE,"检查连接与保护状态，检测 AI 和流媒体入口",()->a.open(Checkup.TITLE));
        rule(c,47);
        link(c,"ChartNoAxesCombined","查看流量统计","今日、近 7 天和近 30 天",()->a.open("本机流量统计"));
        rule(c,47);
        Diagnostics.trafficSettings(this,c);
        c=card();
        link(c,"Globe2","网站测试与 IP","测试网站、查询出口 IP",()->a.open("网站测试与 IP"));
        rule(c,47);
        Diagnostics.ipSettings(this,c);
        hint(body,"仅在网站测试页自动刷新 IP。查询服务可以看到出口 IP。");
    }
    private void developer() {
        boolean enabled=state.optBoolean("developerOptions");
        LinearLayout c=card();
        boolean concord=ConnectionPolicy.concord(state);
        toggle(c,"SlidersHorizontal","开发者选项","显示内核切换、日志级别和诊断导出",enabled,on->{
            if (!on && concord) off(()->app.edit(true,null,"developerOptions",false,"coreBackend","mihomo"));
            else app.save("developerOptions",on,"coreBackend","mihomo");
        });
        if (!enabled) return;
        rule(c,47);
        item(c,"Cpu","代理内核",CoreBackend.label(state)+"  ·  关闭开发者选项会恢复 Mihomo");
        put(c,segments(new String[]{"Mihomo","Concord"},concord?1:0,k->{
            if ((k==1)==concord) return;
            off(()->app.edit(true,()->app.toast("下次连接将使用 "+CoreBackend.label(app.state)),
                    "coreBackend",k==1?"concord":"mihomo"));
        }),0);
        space(c,12);
        rule(c,0);
        if (concord) item(c,"Info","Concord 实验性支持","随应用更新。若订阅不兼容，请切回 Mihomo。");
        Diagnostics.logSettings(this,c);
        Diagnostics.logActions(this,c);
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
        link(c,"Zap","快捷设置磁贴","在系统下拉面板连接或断开 MaoLink",()->MaoTile.offer(this));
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
        int port=state.optInt("port",10090);
        hint(body,"本机应用可通过这个地址接入 MaoLink。HTTP 与 SOCKS5 共用端口。");
        LinearLayout c=card();
        option(c,"Cable","本地代理端口",String.valueOf(port),()->off(()->edit("本地代理端口",String.valueOf(port),"10090",
                "HTTP 和 SOCKS5 共用回环地址，可设置 1024 至 65535。",v->app.edit(true,null,"port",port(v,1024)))));
        rule(c,47);
        link(c,"Copy","复制地址",endpoint(port),()->a.copyText(endpoint(port)));
        heading(body,"终端代理");
        c=card();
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
        link(c,"Activity","前往节点测速","在节点页单独或批量发起",()->a.tab(MainActivity.NODES));
        hint(body,"测速会通过对应节点请求 www.gstatic.com/generate_204。手动测速不会自动开启系统 VPN。");
    }
    private void network() {
        boolean strict=ConnectionPolicy.strict(state);
        LinearLayout c=card();
        link(c,"Activity","实时连接","查看流量、筛选或关闭连接",()->a.open("实时连接"));
        rule(c,47);
        toggle(c,"Shield","允许直连回退",strict?"严格保护 · 仅 VPN 和全局代理":"允许规则分流和仅本地端口，断线后可能直连",
                !strict,on->off(()->changeFallback(on)));
        rule(c,47);
        displayedVpnStatus=vpnStatus(strict);
        link(c,"ShieldCheck","系统 VPN 设置",displayedVpnStatus,()->{
            try { a.startActivity(new Intent(Settings.ACTION_VPN_SETTINGS)); }
            catch (Exception ignored) { info("系统 VPN 设置","打开系统设置中的网络与互联网 → VPN，选择 MaoLink。"); }
        });
        if (strict) {
            hint(body,Build.VERSION.SDK_INT<29?"严格保护需要 Android 10 或更高版本。当前系统需允许直连回退才能连接。":
                    "请在系统中为 MaoLink 开启「始终开启 VPN」和「阻止无 VPN 的连接」。后者会在主动断开时继续阻止联网。");
        } else hint(body,"系统 VPN 锁定独立生效。允许回退后，系统仍可能阻止设备直连。");
        heading(body,"DNS 与 IPv6");
        c=card();
        toggle(c,"Network","IPv6","在隧道和内核 DNS 中启用 IPv6",state.optBoolean("ipv6"),on->off(()->app.edit(true,null,"ipv6",on)));
        rule(c,47);
        toggle(c,"Router","DNS 覆写",strict?"严格保护时仅节点 DNS 覆写生效":"关闭时使用系统 DNS 和订阅的节点解析设置",
                state.optBoolean("dnsOverride"),on->off(()->app.edit(true,null,"dnsOverride",on)));
        rule(c,47);
        link(c,"Globe2","常规 DNS",state.optString("dns").isEmpty()?"跟随系统":state.optString("dns"),()->dns(false));
        rule(c,47);
        link(c,"Server","节点 DNS",state.optString("nodeDns").isEmpty()?"沿用订阅解析配置":state.optString("nodeDns"),()->dns(true));
        hint(body,strict?"严格保护使用经代理的加密 DNS。常规 DNS 在允许直连回退后生效。":"节点 DNS 只解析代理服务器的域名。");
    }
    void refreshVpnStatus() {
        if (app.status==App.ON && !vpnStatus(ConnectionPolicy.strict(app.state)).equals(displayedVpnStatus))
            a.changed();
    }
    private String vpnStatus(boolean strict) {
        MaoVpn service=app.owner;
        if (service==null || status!=App.ON || Build.VERSION.SDK_INT<29)
            return strict?"连接时检查系统 VPN 锁定":"管理始终开启 VPN 和系统锁定";
        try {
            if (service.systemProtected()) return "始终开启 VPN 和系统锁定均已启用";
            if (strict) return "系统锁定未生效，请检查 VPN 设置";
            return service.isAlwaysOn()?"始终开启 VPN 已启用，系统未锁定":"未启用系统 VPN 锁定";
        } catch (RuntimeException e) { return "无法读取锁定状态，请在系统设置中确认"; }
    }
    private void changeFallback(boolean allow) {
        if (!allow) {
            if (app.profile!=null && !app.profile.strictSelectionAvailable(Profile.active(state))) {
                info("严格保护","此组没有可用代理，请选择其他代理组。");
                return;
            }
            if (Build.VERSION.SDK_INT<29) {
                info("严格保护","当前系统无法核验 VPN 锁定。严格保护需要 Android 10 或更高版本。");
                return;
            }
            if (!"all".equals(state.optString("applicationMode","all"))) {
                confirm("恢复全部应用","严格保护会接管全部应用，保留已选列表。之后如需按应用代理，请手动重新选择模式。",
                        "确认",()->app.edit(true,null,"allowDirectFallback",false,"applicationMode","all"));
            } else app.edit(true,null,"allowDirectFallback",false);
            return;
        }
        String transport=state.optBoolean("vpn",true)?"VPN 模式":"仅本地端口";
        String mode=MODE_NAMES[index(MODES,state.optString("mode","rule"))];
        confirm("允许直连回退","将恢复「"+transport+"」和「"+mode+"」路由。直连可能暴露本地公网 IP。系统 VPN 锁定需在系统设置中单独管理。",
                "允许",()->app.edit(true,null,"allowDirectFallback",true));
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
        String key=landing?"landings":"rules", enable=landing?"landingEnabled":"rulesEnabled";
        JSONArray items=array(policy,key);
        LinearLayout top=card();
        toggle(top,landing?"Server":"ListFilter",landing?"启用落地代理":"启用自定义规则",
                landing?"先经过所选节点，再从远端 SOCKS5 服务器访问网站":
                        ConnectionPolicy.mode(state).equals("rule")?"按列表顺序优先匹配":"规则已保留，仅在规则模式下生效",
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
        LinearLayout c=card();
        item(c,"Cpu","MaoLink  "+VERSION,"Android  ·  "+CoreBackend.label(state)+"  ·  随安装包更新");
        rule(c,47);
        link(c,"ExternalLink","作者","DSQH（淡水千痕） · bilibili",()->{
            try { a.startActivity(new Intent(Intent.ACTION_VIEW,Uri.parse("https://space.bilibili.com/247027649"))); }
            catch (Exception e) { app.toast("未找到浏览器"); }
        });
        rule(c,47);
        link(c,"BookOpen","软件许可","MaoLink  ·  Mihomo  ·  Concord  ·  Qt Core 6.10.2",()->{
            try {
                String[] files=a.getAssets().list("licenses");
                if (files==null) return;
                menu("软件许可",files,-1,k->{
                    try { info(files[k],str(asset(a,"licenses/"+files[k]))); }
                    catch (Exception ex) { app.toast("许可文件读取失败"); }
                });
            } catch (Exception ex) { app.toast("许可文件读取失败"); }
        });
        hint(body,"订阅、节点凭据与统计保存在本机。网站测试、测速、同步和 IP 查询会向相应的服务发起网络请求。");
    }
    private void data() {
        LinearLayout c=card();
        link(c,"Cloud","订阅管理",array(state,"subscriptions").length()+" 份  ·  本机加密保存",()->a.tab(MainActivity.SUBS));
        rule(c,47);
        link(c,"Smartphone","系统应用信息","通知、权限与存储",()->{
            try { a.startActivity(new Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS,Uri.parse("package:"+a.getPackageName()))); }
            catch (Exception ignored) { app.toast("请从手机系统设置进入应用信息"); }
        });
        hint(body,"密钥由 Android Keystore 管理。卸载应用或在系统中清除数据将失去本机配置。导出文件由你选择保存位置。");
    }
}
