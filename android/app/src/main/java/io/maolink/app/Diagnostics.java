package io.maolink.app;

import android.os.SystemClock;
import android.view.*;
import android.widget.*;
import java.net.*;
import java.util.*;
import java.util.concurrent.*;
import java.util.concurrent.atomic.*;
import javax.net.ssl.HttpsURLConnection;
import org.json.*;
import static android.view.ViewGroup.LayoutParams.*;
import static io.maolink.app.Util.*;

final class Diagnostics extends Ui {
    private static final String[] IP={"ipwho.is","ipapi.co","api.ip.sb"};
    private static final String[] IP_URL={"https://ipwho.is/","https://ipapi.co/json/","https://api.ip.sb/geoip"};
    private static final int[] REFRESH={0,1,5,15};
    private static final String[] INTERVAL={"手动","每 1 分钟","每 5 分钟","每 15 分钟"};
    static final class Checks {
        final ConcurrentHashMap<String,String> results=new ConcurrentHashMap<>();
        final AtomicBoolean running=new AtomicBoolean(),cancel=new AtomicBoolean(),querying=new AtomicBoolean();
        final Set<HttpURLConnection> active=ConcurrentHashMap.newKeySet();
        volatile String ipMessage="尚未查询";
        volatile long next;
        void stop() { cancel.set(true); for (HttpURLConnection c:active) c.disconnect(); }
    }
    private final Map<String,TextView> labels=new HashMap<>();
    private final List<JSONObject> visible=new ArrayList<>();
    private final Checks checks;
    private TextView batch,ip,query,total;
    private LinearLayout report;
    private long drawn;
    Diagnostics(MainActivity a) {super(a); checks=a.checks;}
    @Override void build() {
        page();
        switch (a.detail) {
            case "运行日志": logs(); break;
            case "本机流量统计": statistics(); break;
            default: sites();
        }
    }
    @Override void leave() {
        if (batch!=null && !a.detail.equals("网站测试与 IP")) {
            checks.stop(); checks.next=0;
        }
    }
    @Override void tick() {
        if (batch!=null) {
            for (Map.Entry<String,TextView> item:labels.entrySet()) {
                String host=item.getKey();
                String direct=checks.results.getOrDefault("d"+host,"—");
                String proxy=checks.results.getOrDefault("p"+host,"—");
                item.getValue().setText("直连  "+direct+"     经内核  "+proxy);
            }
            batch.setText(checks.running.get()?checks.cancel.get()?"正在停止":"停止测试":t("批量测试"));
            ip.setText(checks.ipMessage);
            query.setText(checks.querying.get()?"查询中…":"查询 IP");
            if (state.optInt("refreshIp")>0 && SystemClock.elapsedRealtime()>=checks.next && app.observer==a)
                queryIp();
        }
        if (total!=null && app.status==App.ON && SystemClock.elapsedRealtime()-drawn>5000) drawTotals();
    }
    private void logs() {
        String[] levels=App.LEVELS;
        LinearLayout c=card();
        option(c,"ScrollText","日志级别",t(levels[state.optInt("logLevel",1)]),()->menu("日志级别",levels,
                state.optInt("logLevel",1),k->app.save("logLevel",k)));
        rule(c,47);
        String[] filter={"全部","调试","信息","警告","错误"};
        option(c,"ListFilter","筛选",filter[a.level],()->menu("筛选",filter,a.level,k->{a.level=k;a.changed();}));
        LinearLayout controls=actions(c,7);
        act(controls,"清空",false,()->confirm("清空日志","清除当前内存中的应用事件。","清空",()->{app.clearEvents();a.changed();}));
        act(controls,"导出诊断",true,()->a.saveDocument("MaoLink-diagnostic-"+date("yyyyMMdd",System.currentTimeMillis())+".json",app.report()));
        space(c,8);
        hint(body,"最近 250 条应用事件。导出仅包含版本、运行状态、数量和固定事件名称，不含访问记录或订阅内容。");
        List<JSONObject> events=app.events();
        LinearLayout logs=card(); int n=0;
        for (JSONObject e:events) {
            int level=e.optInt("level");
            if (a.level!=0 && level!=a.level-1) continue;
            if (n++>0) rule(logs,0);
            LinearLayout r=actions(logs,0); pad(r,0,12);
            add(r,one(date("HH:mm:ss",e.optLong("time")),11,p.muted,false),WRAP_CONTENT,WRAP_CONTENT); space(r,8);
            add(r,pill(levels[level],level>=2?p.red:p.accent),WRAP_CONTENT,WRAP_CONTENT); space(r,9);
            fill(r,text(e.optString("event"),13,p.ink,false));
        }
        if (n==0) add(logs,center("暂无事件",13,p.muted,false),MATCH_PARENT,56);
    }
    private void statistics() {
        put(body,segments(new String[]{"今日","近 7 天","近 30 天"},a.days,k->{a.days=k;a.draw(0);}),7);
        LinearLayout c=card(body,11,16,16);
        total=text("",20,p.ink,true); put(c,total,0);
        report=column(); put(c,report,7);
        drawTotals();
        heading(body,"记录选项");
        LinearLayout options=card();
        toggle(options,"Activity","本机流量统计","仅累计经过内核的流量",state.optBoolean("statistics",true),v->app.save("statistics",v));
        rule(options,47);
        toggle(options,"Globe2","域名排行","按实时连接采样，短连接可能未计入",state.optBoolean("keepHosts"),v->
                confirm("域名排行",v?"将在本机加密保存近 30 天的访问域名和流量。":"将清除已有域名排行，保留每日总量。",
                        v?"开启":"关闭并清除",()->app.save("keepHosts",v)));
        rule(options,47);
        link(options,"Trash2","清除流量记录","",()->confirm("清除流量记录","清除本机历史记录后无法恢复。","清除",
                ()->app.task(()->app.traffic.clear(app.vault,false),null)));
    }
    private void drawTotals() {
        drawn=SystemClock.elapsedRealtime();
        JSONObject view=app.traffic.summary(new int[]{1,7,30}[a.days],new String[]{"all","proxy","direct"}[a.rank]);
        long rx=view.optLong("download"),tx=view.optLong("upload");
        total.setText(fmt(rx+tx));
        report.removeAllViews();
        LinearLayout numbers=actions(report,0);
        fill(numbers,one("↓  "+t("下载")+"   "+fmt(rx),13,p.good,false));
        fill(numbers,one("↑  "+t("上传")+"   "+fmt(tx),13,p.accent,false));
        JSONArray days=array(view,"totals");
        if (days.length()>1) {
            long max=1;
            for (int i=0;i<days.length();i++) {
                JSONObject d=days.optJSONObject(i);
                max=Math.max(max,d.optLong("download")+d.optLong("upload"));
            }
            LinearLayout chart=actions(report,18); chart.setGravity(Gravity.BOTTOM);
            for (int i=days.length()-1;i>=0;i--) {
                JSONObject day=days.optJSONObject(i);
                long down=day.optLong("download"),up=day.optLong("upload");
                LinearLayout bar=column(); bar.setGravity(Gravity.BOTTOM);
                View upload=new View(a); upload.setBackground(bg(p.accent,3));
                View download=new View(a); download.setBackground(bg(p.green,3));
                add(bar,upload,MATCH_PARENT,(int)(78f*up/max)); add(bar,download,MATCH_PARENT,Math.max(2,(int)(78f*down/max)));
                add(chart,bar,0,80,1,1,0,1,0);
                click(bar,()->info(day.optString("day"),"下载  "+fmt(down)+"\n上传  "+fmt(up)));
            }
            LinearLayout legend=actions(report,4);
            fill(legend,one(days.optJSONObject(days.length()-1).optString("day"),11,p.muted,false));
            add(legend,one("今日",11,p.muted,false),WRAP_CONTENT,WRAP_CONTENT);
        }
        if (!state.optBoolean("keepHosts")) return;
        heading(report,"域名排行");
        put(report,segments(new String[]{"全部","代理","直连"},a.rank,k->{a.rank=k;drawTotals();}),9);
        JSONObject names=object(view,"names");
        ArrayList<String> sorted=new ArrayList<>(); for (Iterator<String> it=names.keys();it.hasNext();) sorted.add(it.next());
        sorted.sort((one,two)->Long.compare(names.optLong(two),names.optLong(one)));
        if (sorted.isEmpty()) hint(report,"暂无采样数据");
        for (int i=0;i<Math.min(20,sorted.size());i++) {
            String host=sorted.get(i);
            LinearLayout r=actions(report,12);
            fill(r,one((i+1)+"   "+host,13,p.ink,false)); space(r,8);
            add(r,one(fmt(names.optLong(host)),13,p.muted,false),WRAP_CONTENT,WRAP_CONTENT);
        }
    }
    private void sites() {
        LinearLayout c=card();
        int provider=state.optInt("ipService");
        option(c,"MapPin","出口 IP",IP[provider],()->menu("IP 查询服务",IP,provider,k->{
            checks.ipMessage="尚未查询"; checks.next=0; app.save("ipService",k);
        }));
        rule(c,47);
        option(c,"Clock3","自动刷新",INTERVAL[state.optInt("refreshIp")],()->menu("自动刷新",INTERVAL,state.optInt("refreshIp"),
                k->{checks.next=0;app.save("refreshIp",k);}));
        ip=hint(c,checks.ipMessage);
        query=button("查询 IP",true,this::queryIp);
        add(c,query,MATCH_PARENT,44,0,0,10,0,8);
        hint(body,"查询服务能看到出口 IP。已连接时通过内核查询，断开时通过直连查询。离开此页后暂停自动刷新。");
        heading(body,"网站测试");
        LinearLayout controls=actions(body,9);
        batch=act(controls,"批量测试",true,()->{
            if (checks.running.get()) checks.stop(); else run(new ArrayList<>(visible));
        });
        act(controls,"添加域名",false,this::addSite);
        put(body,segments(new String[]{"全部","国内","海外","自定义"},a.sitesFilter,k->{a.sitesFilter=k; a.changed();}),10);
        hint(body,"请求 HTTPS 网站头部并记录状态码和耗时。连接后同时测量经内核的结果，点击单项可以重测。");
        try {
            JSONArray all=new JSONArray(str(asset(a,"sites.json"))), custom=array(state,"sites");
            for (int i=0;i<custom.length();i++) all.put(custom.get(i));
            LinearLayout list=card();
            for (int i=0;i<all.length();i++) {
                JSONObject site=all.getJSONObject(i);
                if (a.sitesFilter!=0 && a.sitesFilter!=site.optInt("group")) continue;
                String host=site.getString("host");
                visible.add(site);
                if (visible.size()!=1) rule(list,0);
                LinearLayout row=actions(list,0); pad(row,0,10);
                LinearLayout label=column(); fill(row,label);
                put(label,one(site.optString("name"),14,p.ink,true),0);
                if (!site.optString("name").equals(host)) put(label,one(host,11,p.muted,false),2);
                labels.put(host,put(label,one("—",11.5f,p.muted,false),6));
                add(row,action("RefreshCw","测试",()->run(Collections.singletonList(site))),42,44);
                if (site.optInt("group")==3) add(row,action("Trash2","删除",()->removeSite(host)),42,44);
                click(label,()->run(Collections.singletonList(site)));
            }
            if (visible.isEmpty()) add(list,center("还没有自定义域名",14,p.muted,false),MATCH_PARENT,60);
        } catch (Exception e) { hint(body,"预设读取失败"); }
    }
    private void addSite() {
        edit("添加域名","","example.com","仅支持公共域名，不要填写路径或参数。",value->{
            String host=IDN.toASCII(value.toLowerCase(Locale.ROOT).replaceFirst("^https://","").replaceFirst("/$",""),IDN.USE_STD3_ASCII_RULES);
            if (host.length()>253 || !host.matches("(?:[a-z0-9-]+\\.)+(?:[a-z]{2,63}|xn--[a-z0-9-]+)"))
                throw new IllegalArgumentException("请填写有效域名");
            https("https://"+host);
            JSONArray sites=array(copy(state),"sites");
            if (sites.length()>=30) throw new IllegalArgumentException("最多添加 30 个网站");
            try {
                JSONArray presets=new JSONArray(str(asset(a,"sites.json")));
                for (JSONArray data:new JSONArray[]{presets,sites}) for (int k=0;k<data.length();k++)
                    if (host.equals(data.getJSONObject(k).optString("host"))) throw new IllegalArgumentException("网站已存在");
            } catch (java.io.IOException | JSONException ex) { throw new IllegalArgumentException("无法读取网站列表"); }
            sites.put(obj("name",host,"host",host,"group",3)); a.sitesFilter=3;
            app.save("sites",sites);
        });
    }
    private void removeSite(String host) {
        confirm("删除域名",host,"删除",()->{
            JSONArray sites=array(copy(state),"sites");
            for (int i=0;i<sites.length();i++) if (host.equals(sites.optJSONObject(i).optString("host"))) sites.remove(i);
            app.save("sites",sites);
        });
    }
    private void run(List<JSONObject> targets) {
        if (targets.isEmpty() || !checks.running.compareAndSet(false,true)) return;
        checks.cancel.set(false);
        Core core=app.core;
        AtomicInteger tasks=new AtomicInteger(targets.size());
        for (JSONObject site:targets) {
            String host=site.optString("host");
            checks.results.remove("d"+host); checks.results.remove("p"+host);
            app.network.execute(()->{
                try {
                    if (checks.cancel.get()) return;
                    checks.results.put("d"+host,test(host,null));
                    if (!checks.cancel.get() && core!=null && core==app.core)
                        checks.results.put("p"+host,test(host,core));
                } finally {
                    if (tasks.decrementAndGet()==0) checks.running.set(false);
                    app.tick();
                }
            });
        }
        tick();
    }
    private String test(String host,Core core) {
        if (core==null && !app.state.optBoolean("allowDirectFallback",false)) return "保护中";
        HttpsURLConnection c=null;
        try {
            long start=SystemClock.elapsedRealtime();
            URL url=https("https://"+host+"/");
            if (core==null) checkHost(url);
            c=(HttpsURLConnection)url.openConnection(core==null?Proxy.NO_PROXY:localProxy(core.port));
            c.setUseCaches(false); c.setInstanceFollowRedirects(false);
            c.setConnectTimeout(5500); c.setReadTimeout(5500);
            c.setRequestMethod("HEAD"); c.setRequestProperty("Connection","close");
            checks.active.add(c);
            int code=c.getResponseCode();
            return code+" · "+(SystemClock.elapsedRealtime()-start)+" ms";
        } catch (Exception failed) { return checks.cancel.get()?"已取消":"无响应"; }
        finally { if (c!=null) { checks.active.remove(c); c.disconnect(); } }
    }
    private void queryIp() {
        if (!checks.querying.compareAndSet(false,true)) return;
        int provider=state.optInt("ipService");
        checks.next=SystemClock.elapsedRealtime()+REFRESH[state.optInt("refreshIp")]*60000L;
        Core core=app.core;
        query.setText("查询中…");
        app.network.execute(()->{
            HttpsURLConnection c=null;
            try {
                if (core==null && !app.state.optBoolean("allowDirectFallback",false)) {
                    checks.ipMessage="网络保护已开启，请连接 VPN 后查询";
                    return;
                }
                URL target=https(IP_URL[provider]);
                c=(HttpsURLConnection)target.openConnection(core==null?Proxy.NO_PROXY:localProxy(core.port));
                c.setInstanceFollowRedirects(false); c.setConnectTimeout(8000); c.setReadTimeout(8000);
                c.setRequestProperty("User-Agent","MaoLink/"+VERSION);
                JSONObject result=json(read(c.getInputStream(),16384));
                String addr=Util.text(result,"ip");
                if (!addr.matches("[a-fA-F0-9:.]{3,45}") || !isPublic(InetAddress.getByName(addr))) throw new java.io.IOException();
                String isp=Util.text(result,"isp","org","organization");
                if (isp.isEmpty()) isp=Util.text(object(result,"connection"),"isp","org");
                if (provider==app.state.optInt("ipService"))
                    checks.ipMessage=addr+"   ·   "+(core==null?"直连":"经内核")+"\n"+
                            Util.text(result,"country_name","country")+" "+Util.text(result,"region")+" "+
                            Util.text(result,"city")+" "+isp+"   "+date("HH:mm",System.currentTimeMillis());
            } catch (Exception error) { checks.ipMessage="查询失败，请检查网络或切换服务"; }
            finally {
                if (c!=null) c.disconnect();
                checks.querying.set(false); app.tick();
            }
        });
    }
}
