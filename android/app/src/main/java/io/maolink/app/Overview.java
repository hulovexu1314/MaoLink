package io.maolink.app;

import android.graphics.*;
import android.graphics.drawable.GradientDrawable;
import android.view.*;
import android.widget.*;
import org.json.JSONObject;
import static android.view.ViewGroup.LayoutParams.*;
import static io.maolink.app.Palette.*;
import static io.maolink.app.Util.*;

final class Overview extends Ui {
    private static final String[] MODULES={"路由模式与连接方式","本次用量与速率","速率曲线","订阅套餐摘要","网络诊断与服务检测","网站测试与 IP","实时连接"};
    private static final int DEFAULT_HOME=63;
    private boolean visible(int section) {
        return (state.optInt("homeModules",DEFAULT_HOME)&(1<<section))!=0;
    }
    void customize() {
        boolean[] selected=new boolean[MODULES.length];
        String[] names=MODULES.clone();
        for (int i=0;i<names.length;i++) { selected[i]=visible(i); names[i]=t(names[i]); }
        show(builder().setTitle("自定义概览").setMultiChoiceItems(names,selected,(d,i,v)->{
                    selected[i]=v;
                    android.widget.ListView choices=((android.app.AlertDialog)d).getListView();
                    if (i==2 && v) { selected[1]=true; choices.setItemChecked(1,true); }
                    if (i==1 && !v) { selected[2]=false; choices.setItemChecked(2,false); }
                })
                .setNegativeButton(t("取消"),null)
                .setNeutralButton("恢复默认",(d,i)->app.save("homeModules",DEFAULT_HOME))
                .setPositiveButton(t("保存"),(d,k)->{
                    int mask=0;
                    for (int i=0;i<selected.length;i++) if (selected[i]) mask|=1<<i;
                    app.save("homeModules",mask);
                }),false);
    }
    private TextView time,rx,tx,total,node;
    private Plot down,up;
    private TextView latency;
    private ImageView nodeIcon;
    private String displayed="";
    private long nextProbe;
    private boolean probing;
    Overview(MainActivity a) { super(a); }

    @Override void build() {
        page();
        Core core=app.core;
        boolean strict=ConnectionPolicy.strict(state);
        boolean vpn=status==App.ON && core!=null ? core.vpn : ConnectionPolicy.vpn(state);
        boolean empty=profile==null;
        JSONObject account=empty?Subscriptions.accountWithoutProfile(state):null;
        String label=empty?"添加第一份订阅":new String[]{"尚未连接","正在连接…",vpn?"VPN 已连接":"本地代理已启用","正在断开…"}[status];
        String call=empty?"导入订阅":new String[]{"点击连接","取消连接","断开连接","请稍候"}[status];
        if (account!=null) {
            label=app.subs.pending.equals(account.optString("id"))?"正在同步节点":"猫猫云已登录";
            call="查看账号";
        }
        FrameLayout hero=new FrameLayout(a); hero.setBackground(panel()); hero.setClipToOutline(true);
        add(body,hero,MATCH_PARENT,empty?170:140,0,0,4,0,0);
        hero.addView(new Waves(),new FrameLayout.LayoutParams(MATCH_PARENT,MATCH_PARENT));
        LinearLayout content=row();
        content.setPadding(dp(17),0,dp(14),0); hero.addView(content,new FrameLayout.LayoutParams(MATCH_PARENT,MATCH_PARENT));
        LinearLayout main=column(); fill(content,main);
        TextView h=one(t(label),21,p.ink,true);
        h.setAutoSizeTextTypeUniformWithConfiguration(14,21,1,android.util.TypedValue.COMPLEX_UNIT_SP);
        put(main,h,0); h.setHeight(dp(32));
        if (empty) {
            hint(main,account!=null?"同步账号配置后即可连接。":"导入后即可选择节点与连接方式。");
        } else {
            LinearLayout timing=actions(main,10);
            add(timing,icon("Clock3",16,p.muted),16,16); space(timing,6);
            time=one("00:00:00",14,p.muted,false); fill(timing,time);
            if (state.optBoolean("terminalEnabled")) {
                LinearLayout port=actions(main,3);
                add(port,icon("Smartphone",16,p.muted),16,16); space(port,6);
                String address=endpoint(state.optInt("port",10090));
                add(port,one(address,13,p.muted,false),WRAP_CONTENT,32); space(port,6);
                add(port,icon("Copy",15,p.accent),15,15);
                click(port,()->a.copyText(address)); port.setContentDescription("复制本地地址 "+address);
            }
        }
        LinearLayout power=column(); power.setGravity(Gravity.CENTER_HORIZONTAL);
        FrameLayout rim=new FrameLayout(a);
        GradientDrawable circle=bg(alpha(p.white,123),50);
        circle.setStroke(dp(1),alpha(Color.WHITE,190)); rim.setBackground(circle);
        ImageView key=icon(account!=null?"Cat":empty?"Plus":"Power",37,p.onAccent); pad(key,22,22);
        GradientDrawable d=new GradientDrawable(GradientDrawable.Orientation.TL_BR,
                new int[]{blend(p.solid,Color.WHITE,.18f),blend(p.solid,0xff271987,.22f)});
        d.setCornerRadius(dp(48)); key.setBackground(d);
        key.setElevation(dp(4)); key.setOutlineAmbientShadowColor(p.solid); key.setOutlineSpotShadowColor(p.solid);
        rim.addView(key,new FrameLayout.LayoutParams(dp(80),dp(80),Gravity.CENTER));
        add(power,rim,96,96); add(power,center(t(call),13,p.ink,false),MATCH_PARENT,23,0,0,5,0,0);
        power.setContentDescription(t(call));
        click(power,()->{
            if (account!=null) a.showAccount(account);
            else if (empty) a.tab(MainActivity.SUBS);
            else if (app.status==App.OFF) a.connect();
            else if (app.status!=App.STOPPING) MaoVpn.stop(app);
        });
        add(content,power,112,WRAP_CONTENT);
        if (!empty && ConnectionPolicy.mode(state).equals("rule") &&
                ServiceRouting.unavailable(profile,object(object(state,"policy"),"services")))
            hint(body,"服务分流的出口已失效，将拒绝匹配的请求。请到「设置管理 → 分流」重新选择出口。").setTextColor(p.red);

        if (!empty && status==App.OFF && strict && app.needsVpnLock) {
            LinearLayout protection=card();
            link(protection,"Shield","严格保护未就绪","查看网络设置和直连回退选项",a::networkSettings);
            hint(body,android.os.Build.VERSION.SDK_INT<29 ? "当前系统无法核验 VPN 锁定。严格保护需要 Android 10 或更高版本。"
                    : "在系统 VPN 设置中为 MaoLink 开启「始终开启 VPN」和「阻止无 VPN 的连接」，然后重试。");
        }
        if (!empty) {
            LinearLayout chosen=card(body,11,13,12), r=actions(chosen,0);
            String name=profile.selected(sub,strict);
            nodeIcon=flag(name); add(r,nodeIcon,40,40); space(r,10);
            LinearLayout n=column(); fill(r,n);
            node=one(name.isEmpty()?(profile.first(profile.group(sub),strict).isEmpty()?"此组没有可用代理":t("自动选择")):name,15,p.ink,true);
            put(n,node,0);
            put(n,one(sub.optString("name")+"  ·  "+profile.group(sub),12,p.muted,false),4);
            space(r,6);
            LinearLayout tail=column(); tail.setGravity(Gravity.END);
            latency=one("—",13,p.muted,true);
            put(tail,latency,0);
            put(tail,one(t("切换节点"),12,p.accent,false),3);
            add(r,tail,WRAP_CONTENT,WRAP_CONTENT);
            add(r,icon("ChevronRight",18,p.accent),18,18);
            click(r,()->a.tab(MainActivity.NODES));
        }
        if (visible(3) && !empty) {
            String usage=PlanUsage.summary(sub);
            JSONObject accountData=sub.optJSONObject("account");
            if (accountData!=null) usage="剩余 "+Services.quantity(accountData.optString("left"))+
                    "   ·   到期 "+Services.time(accountData.optString("expires"));
            if (!usage.isEmpty()) link(card(body,11,14,8),"WalletCards","套餐用量",usage,()->a.tab(MainActivity.SUBS));
        }
        if (visible(0)) modes(vpn,strict);
        if (visible(1)) statistics();
        if (visible(4) || visible(5)) {
            LinearLayout links=actions(body,11);
            if (visible(4)) act(links,"诊断与服务检测",false,()->a.open(Checkup.TITLE));
            if (visible(5)) act(links,"网站测试与 IP",false,()->a.open("网站测试与 IP"));
        }
        if (visible(6)) {
            LinearLayout footer=actions(body,5);
            TextView active=center(t("实时连接")+"   ›",14,p.accent,false);
            add(footer,active,0,46,1,0,0,0,0); click(active,()->a.open("实时连接"));
        }
    }
    private void modes(boolean vpn,boolean strict) {
        LinearLayout modes=card(body,11,14,12);
        String[] note={"按订阅与自定义规则分流","全部流量经过所选代理组","全部流量直接连接"};
        int mode=index(MODES,ConnectionPolicy.mode(state));
        section(modes,"Waypoints","路由模式",note[mode],
                "规则模式按分流规则依次匹配。全局模式将请求交给当前代理组，直连模式不使用远端代理。");
        put(modes,segments(MODE_NAMES,mode,k->app.mode(MODES[k])),9);
        space(modes,12); rule(modes,0); space(modes,11);
        section(modes,"Cable","连接方式",vpn?AppRouting.summary(state):"仅供手动配置代理的应用使用",
                "VPN 通过系统授权接管设备流量。仅本地端口会开启 HTTP 与 SOCKS5 监听，需在其他应用中填写本机代理地址。切换前请断开。");
        put(modes,segments(new String[]{"VPN 模式","仅本地端口"},vpn?0:1,
                k->{if (strict && k!=0) app.toast("严格保护需要 VPN。要仅使用本地端口，请先在「设置管理 → 网络」开启「允许直连回退」");
                    else if (k!=0 && !"all".equals(state.optString("applicationMode","all")))
                        app.toast("请先在「设置管理 → 分流」将按应用代理恢复为全部应用");
                    else off(()->app.edit(true,null,"vpn",k==0));}),9);

    }
    private void statistics() {
        LinearLayout stats=card(body,11,14,12);
        LinearLayout title=actions(stats,0);
        fill(title,text(t("本次用量"),14,p.ink,true));
        total=one("0 B",14,p.ink,true); add(title,total,WRAP_CONTENT,WRAP_CONTENT);
        add(title,icon("ChevronRight",17,p.muted),17,17);
        click(title,()->a.open("本机流量统计"));
        LinearLayout r=actions(stats,9);
        rx=meter(r,p.green,"ArrowDown","下载");
        if (visible(2)) { down=new Plot(p.green); add(r,down,0,34,1,8,0,0,0); }
        r=actions(stats,5);
        tx=meter(r,p.accent,"ArrowUp","上传");
        if (visible(2)) { up=new Plot(p.accent); add(r,up,0,34,1,8,0,0,0); }
    }
    private void section(LinearLayout parent,String icon,String title,String hint,String help) {
        LinearLayout r=actions(parent,0);
        add(r,icon(icon,19,p.accent),19,19); space(r,7);
        add(r,text(t(title),14.5f,p.ink,true),WRAP_CONTENT,WRAP_CONTENT); space(r,5);
        add(r,icon("CircleHelp",15,p.accent),15,15); space(r,9);
        TextView note=one(hint,11.5f,p.muted,false); note.setGravity(Gravity.END|Gravity.CENTER_VERTICAL);
        fill(r,note); click(r,()->info(title,help));
    }
    private TextView meter(LinearLayout r,int color,String glyph,String label) {
        add(r,icon(glyph,16,color),16,16); space(r,4);
        add(r,one(t(label),12,p.muted,false),WRAP_CONTENT,WRAP_CONTENT);
        TextView rate=one("0 B/s",14,p.ink,true);
        add(r,rate,91,WRAP_CONTENT,0,7,0,0,0); return rate;
    }
    private String currentNode() {
        String selected=profile.selected(sub,ConnectionPolicy.strict(state));
        return profile.protocols.containsKey(selected) ? selected : app.traffic.current;
    }
    private void updateLatency() {
        Core engine=app.core;
        if (app.status!=App.ON || engine==null || profile!=app.profile || a.screen!=this || app.observer!=a) return;
        String name=currentNode();
        if (!name.equals(displayed)) {
            displayed=name;
            nextProbe=0;
            node.setText(name.isEmpty()?t("自动选择"):name);
            ImageView icon=flag(name);
            nodeIcon.setImageDrawable(icon.getDrawable());
            nodeIcon.setColorFilter(icon.getColorFilter());
            nodeIcon.setPadding(icon.getPaddingLeft(),icon.getPaddingTop(),icon.getPaddingRight(),icon.getPaddingBottom());
            latency.setText("—");
            latency.setTextColor(p.muted);
        }
        long now=android.os.SystemClock.elapsedRealtime();
        if (probing || now<nextProbe || !profile.protocols.containsKey(name) ||
                ConnectionPolicy.mode(state).equals("direct")) return;
        probing=true; nextProbe=now+30000;
        if (latency.getText().toString().equals("—")) latency.setText("测速中");
        app.probes.execute(()->{
            int ms=engine.delay(name);
            app.ui(()->{
                probing=false;
                if (app.core!=engine || app.status!=App.ON || a.screen!=this || !name.equals(currentNode())) return;
                latency.setText(ms>0?ms+" ms":"超时");
                latency.setTextColor(ms>0?p.good:p.red);
            });
        });
    }
    @Override void tick() {
        if (time!=null) time.setText(duration(app.traffic.seconds()));
        if (node!=null) updateLatency();
        if (total==null) return;
        long[][] series=app.traffic.series();
        rx.setText(fmt(series[0][39])+"/s"); tx.setText(fmt(series[1][39])+"/s");
        total.setText(fmt(series[2][0]+series[2][1]));
        if (down!=null) { down.update(series[0]); up.update(series[1]); }
    }
    private final class Waves extends View {
        final Paint paint=new Paint(Paint.ANTI_ALIAS_FLAG);
        Waves() { super(a); }
        @Override protected void onDraw(Canvas canvas) {
            float cx=getWidth()-dp(70),cy=getHeight()*.42f;
            paint.setShader(new RadialGradient(cx,cy,dp(174),alpha(p.solid,p.dark?95:62),
                    alpha(p.solid,0),Shader.TileMode.CLAMP));
            paint.setStyle(Paint.Style.FILL);
            canvas.drawRect(0,0,getWidth(),getHeight(),paint);
            paint.setShader(null); paint.setStyle(Paint.Style.STROKE); paint.setStrokeWidth(dp(1)*.7f);
            for (int i=0;i<5;i++) {
                paint.setColor(alpha(p.accent,44-i*7)); canvas.drawCircle(cx,cy,dp(70+i*24),paint);
            }
        }
    }
    private final class Plot extends View {
        private final int color;
        private final Paint paint=new Paint(Paint.ANTI_ALIAS_FLAG);
        private final Path path=new Path();
        private long[] values=new long[40];
        Plot(int color) { super(a); this.color=color; }
        void update(long[] next) { values=next; invalidate(); }
        @Override protected void onDraw(Canvas canvas) {
            float w=getWidth()-dp(5), h=getHeight()-dp(4);
            long peak=1; for (long n:values) peak=Math.max(peak,n);
            path.reset(); float prev=0;
            for (int i=0;i<values.length;i++) {
                float x=w*i/39f, y=h-(h-dp(4))*values[i]/peak;
                if (i==0) path.moveTo(0,y);
                else path.cubicTo(x-w/78f,prev,x-w/78f,y,x,y);
                prev=y;
            }
            paint.setShader(null); paint.setStyle(Paint.Style.STROKE); paint.setStrokeWidth(dp(1.7f));
            paint.setColor(color); canvas.drawPath(path,paint);
            path.lineTo(w,h); path.lineTo(0,h); path.close();
            paint.setStyle(Paint.Style.FILL);
            paint.setShader(new LinearGradient(0,0,0,h,alpha(color,94),alpha(color,10),Shader.TileMode.CLAMP));
            canvas.drawPath(path,paint);
            paint.setShader(null); paint.setColor(alpha(color,64)); canvas.drawCircle(w,prev,dp(4.3f),paint);
            paint.setColor(color); canvas.drawCircle(w,prev,dp(2.6f),paint);
        }
    }
}
