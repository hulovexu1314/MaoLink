package io.maolink.app;

import android.net.ConnectivityManager;
import android.net.NetworkCapabilities;
import android.os.SystemClock;
import android.widget.*;
import java.io.*;
import java.net.*;
import java.util.*;
import java.util.concurrent.ConcurrentHashMap;
import java.util.concurrent.atomic.AtomicBoolean;
import javax.net.ssl.*;
import org.json.*;
import static io.maolink.app.Util.*;
import static android.view.ViewGroup.LayoutParams.*;

final class Checkup extends Ui {
    static final String TITLE="网络诊断与服务检测";
    private static final int CAP=32768;
    private JSONArray targets;
    private TextView summary,diagnose,services;
    private TextView[] rows;
    private volatile Run run;
    private NodeHealth.Link checkedLink;
    private String checkedNode="";
    private long nextLinkCheck;
    private boolean checkingLink;
    private static final class Run {
        final AtomicBoolean cancelled=new AtomicBoolean();
        final Set<HttpsURLConnection> requests=Collections.newSetFromMap(new ConcurrentHashMap<>());
        final Core core;
        final boolean diagnostic;
        int pending,passed,attempted;
        Run(Core engine,boolean local) { core=engine; diagnostic=local; }
    }
    private final Core initialCore;
    Checkup(MainActivity activity) { super(activity); initialCore=app.core; }
    boolean sameContext() {
        return initialCore==app.core && status==app.status && revision==app.statusRevision &&
                profile==app.profile && state==app.state;
    }
    @Override void build() {
        page();
        try { targets=Native.probeTargets(); }
        catch (Exception e) { hint(card(),"无法加载服务列表"); return; }
        LinearLayout c=card();
        heading(c,"连接检查");
        summary=hint(c,"核对系统网络、订阅、内核、本地端口和保护状态。连接后会经内核请求 Google 和 Cloudflare 的连通性测试地址。");
        diagnose=button("一键诊断",true,()->begin(true,-1));
        add(c,diagnose,MATCH_PARENT,44,0,0,10,0,8);
        rows=new TextView[targets.length()];
        for (int k=0;k<rows.length;k++) {
            JSONObject item=targets.optJSONObject(k);
            if (!item.optBoolean("service"))
                rows[k]=put(c,one(item.optString("name")+"   —",13,p.muted,false),5);
        }
        heading(body,"AI 与流媒体");
        LinearLayout list=card();
        String route="direct".equals(ConnectionPolicy.mode(state))?"当前为直连模式，检测反映直连结果。":
                "仅在已连接时按当前分流请求公开入口。";
        hint(list,route+"站点可见出口 IP，不跟随跳转。结果不代表登录、播放或会员权限。");
        services=button("检测全部服务",false,()->begin(false,-1));
        add(list,services,MATCH_PARENT,44,0,0,9,0,7);
        for (int k=0;k<rows.length;k++) {
            JSONObject item=targets.optJSONObject(k);
            if (item.optBoolean("service")) {
                final int id=k;
                rule(list,0);
                LinearLayout r=actions(list,0); pad(r,0,11);
                LinearLayout desc=column(); fill(r,desc);
                put(desc,one(item.optString("name"),15,p.ink,true),0);
                rows[k]=put(desc,text("待检测",13,p.muted,false),4);
                add(r,action("RefreshCw","检测 "+item.optString("name"),()->begin(false,id)),44,44);
            }
        }
        hint(body,"离开此页停止检测。仅显示本次结果，响应正文不会保存。");
    }
    @Override void leave() { cancel(); }
    private void checkPath(NodeHealth.Link actual) {
        if (checkedLink==null) return;
        String node=app.traffic.current;
        if (checkedLink.same(actual) && (checkedNode.isEmpty() || node.isEmpty() || checkedNode.equals(node))) {
            if (!node.isEmpty()) checkedNode=node;
            return;
        }
        cancel();
        checkedLink=null;
        for (int i=0;i<rows.length;i++) {
            JSONObject target=targets.optJSONObject(i);
            rows[i].setText(target.optBoolean("service")?"待检测":target.optString("name")+"   —");
            rows[i].setTextColor(p.muted);
        }
        summary.setText("网络或节点已变化，请重新检测。");
    }
    @Override void tick() {
        long now=SystemClock.elapsedRealtime();
        if (checkedLink==null || checkingLink || now<nextLinkCheck) return;
        checkingLink=true;
        nextLinkCheck=now+1500;
        final NodeHealth.Link previous=checkedLink;
        app.worker.execute(()->{
            NodeHealth.Link current=NodeHealth.link(app);
            app.ui(()->{
                checkingLink=false;
                if (a.screen==this && checkedLink==previous) checkPath(current);
            });
        });
    }
    private void cancel() {
        Run old=run; run=null;
        if (old==null) return;
        old.cancelled.set(true);
        // Closing a pending TLS socket can block. Keep it off the UI thread
        // and out of the pool which may already be occupied by the requests.
        if (!old.requests.isEmpty()) app.probes.execute(()->{
            for (HttpsURLConnection request:old.requests) {
                try { request.disconnect(); } catch (RuntimeException ignored) {}
            }
        });
        for (TextView row:rows) if (row.getText().toString().endsWith("检测中…"))
            row.setText(row.getText().toString().replace("检测中…","已取消"));
        if (old.diagnostic) summary.setText("已取消诊断");
        controls(null);
    }
    private void controls(Run job) {
        diagnose.setText(job!=null && job.diagnostic?"停止诊断":"一键诊断");
        services.setText(job!=null && !job.diagnostic?"停止检测":"检测全部服务");
        diagnose.setEnabled(job==null || job.diagnostic);
        services.setEnabled(job==null || !job.diagnostic);
    }
    private void begin(boolean local,int id) {
        if (run!=null) {
            if (id<0) cancel(); else app.toast("请先停止当前检测");
            return;
        }
        final Core engine=app.core;
        if (app.status==App.STARTING || app.status==App.STOPPING) {
            app.toast("请等待连接状态稳定"); return;
        }
        if (!local && (app.status!=App.ON || engine==null)) { app.toast("请先连接后再检测服务"); return; }
        NodeHealth.Link path=NodeHealth.link(app);
        checkPath(path);
        checkedLink=path;
        checkedNode=app.traffic.current;
        final Run job=new Run(engine,local);
        run=job; controls(job);
        if (local) {
            summary.setText("正在核对本机状态…");
            for (int k=0;k<rows.length;k++)
                if (!targets.optJSONObject(k).optBoolean("service")) rows[k].setText(targets.optJSONObject(k).optString("name")+"   —");
            app.network.execute(()->{
                StringBuilder report=new StringBuilder();
                boolean online=false;
                try { online=inspect(job,report); }
                catch (Exception e) { report.append("状态读取失败，请稍后重试。"); }
                final boolean ready=online;
                app.ui(()->{
                    if (!valid(job)) return;
                    summary.setText(report.toString().trim());
                    if (ready) dispatch(job,-1);
                    else { summary.append("\n未发出外部请求。"); controls(null); run=null; }
                });
            });
        } else dispatch(job,id);
    }
    private boolean inspect(Run job,StringBuilder result) throws Exception {
        ConnectivityManager cm=app.getSystemService(ConnectivityManager.class);
        NetworkCapabilities caps=cm==null?null:cm.getNetworkCapabilities(cm.getActiveNetwork());
        result.append(caps==null?"未发现活动网络，请检查 Wi-Fi 或移动数据。\n":
                caps.hasCapability(NetworkCapabilities.NET_CAPABILITY_VALIDATED)?"系统报告网络已验证\n":"系统尚未验证当前网络\n");
        result.append(profile==null?"请先导入可用订阅\n":"当前配置已载入\n");
        boolean strict=ConnectionPolicy.strict(state);
        MaoVpn owner=app.owner;
        if (strict) result.append(owner!=null && owner.systemProtected()?"VPN 锁定已确认\n":"严格保护未确认，请检查系统 VPN 设置。\n");
        else result.append("允许直连回退已开启\n");
        if (job.core==null) {
            int port=state.optInt("port",10090);
            try (ServerSocket listener=new ServerSocket(port,1,InetAddress.getByName("127.0.0.1"))) {
                result.append("本地 TCP 端口 ").append(listener.getLocalPort()).append(" 可用，连接后可检测出口。");
            } catch (IOException failure) { result.append("本地 TCP 端口不可用，请在代理设置中更换端口。"); }
            return false;
        }
        if (strict && (owner==null || !owner.systemProtected() || !job.core.vpn)) return false;
        if (!job.core.alive()) { result.append("内核未运行，请重新连接。"); return false; }
        try {
            JSONObject cfg=job.core.call("GET","/configs",null,2000);
            if (!CoreBackend.matches(cfg,job.core.port,job.core.vpn,job.core.concord)) {
                result.append("内核状态与配置不一致，请重新连接。"); return false;
            }
        } catch (Exception failure) { result.append("内核控制接口无响应，请重新连接。"); return false; }
        result.append("内核与端口配置已确认 · ").append(job.core.vpn?"VPN":"本地代理").append("\n");
        try (Socket socket=new Socket()) {
            socket.connect(new InetSocketAddress("127.0.0.1",job.core.port),1200);
            result.append("本地 TCP 端口 ").append(job.core.port).append(" 可连接");
        } catch (IOException e) { result.append("本地代理端口无响应，请重新连接。"); return false; }
        return true;
    }
    private boolean valid(Run job) {
        if (run!=job || job.cancelled.get() || a.screen!=this) return false;
        if (!sameContext() || app.core!=job.core) { cancel(); return false; }
        return true;
    }
    private void dispatch(Run job,int chosen) {
        for (int k=0;k<rows.length;k++) {
            final int id=k;
            JSONObject item=targets.optJSONObject(k);
            if (item.optBoolean("service")==job.diagnostic || chosen>=0 && id!=chosen) continue;
            String prefix=job.diagnostic?item.optString("name")+"   ":"";
            rows[id].setText(prefix+"检测中…");
            rows[id].setTextColor(p.muted);
            job.pending++;
            app.network.execute(()->{
                if (job.cancelled.get()) return;
                String value=check(job,id,item);
                app.ui(()->{
                    if (!valid(job)) return;
                    boolean ok=value.startsWith("连通 ") || value.startsWith("入口可访问 ");
                    rows[id].setText(prefix+value);
                    rows[id].setTextColor(ok?p.good:p.ink);
                    if (ok) job.passed++;
                    job.attempted++;
                    if (--job.pending==0) {
                        if (job.diagnostic) summary.append("\n\n"+advice(job.passed,job.attempted));
                        run=null; controls(null);
                    }
                });
            });
        }
    }
    static String advice(int passed,int attempted) {
        if (attempted==0) return "没有执行外部请求。";
        if (passed==attempted) return "参考站点连通。若仅某个服务异常，请单独检测该服务并核对命中规则。";
        return passed>0?"仅部分站点连通。请核对分流规则或 DNS，再换节点对比。":
                "未收到预期响应。请检查本机网络，重测当前节点并对比其他节点。";
    }
    private String check(Run job,int id,JSONObject item) {
        HttpsURLConnection c=null;
        long start=SystemClock.elapsedRealtime();
        try {
            if (app.status!=App.ON || app.core!=job.core || job.core==null || job.core.port<=0) return "连接已改变";
            if (ConnectionPolicy.strict(app.state)) {
                MaoVpn owner=app.owner;
                if (owner==null || !job.core.vpn || !owner.systemProtected()) return "请先确认 VPN 锁定";
            }
            URL url=https("https://"+item.optString("host")+item.optString("path"));
            c=(HttpsURLConnection)url.openConnection(localProxy(job.core.port));
            c.setUseCaches(false); c.setInstanceFollowRedirects(false);
            c.setConnectTimeout(4500); c.setReadTimeout(4500);
            c.setRequestProperty("Accept-Encoding","identity"); c.setRequestProperty("Connection","close");
            c.setRequestProperty("User-Agent","MaoLink/"+VERSION);
            job.requests.add(c);
            if (job.cancelled.get()) return "已取消";
            int code=c.getResponseCode();
            byte[] sample=new byte[0];
            if (item.optBoolean("service") && (code==200 || code==403)) {
                try (InputStream in=code==200?c.getInputStream():c.getErrorStream()) {
                    if (in!=null) sample=prefix(in,job.cancelled,start);
                }
            }
            String loc=c.getHeaderField("Location");
            String msg=Native.probeVerdict(id,code,sample,loc==null?"":loc.split("[?#]",2)[0]);
            return msg+" · "+code+" · "+(SystemClock.elapsedRealtime()-start)+" ms";
        } catch (SocketTimeoutException e) { return "超时"; }
        catch (SSLException e) { return "TLS 连接失败"; }
        catch (UnknownHostException e) { return "解析失败"; }
        catch (Exception e) { return "连接或响应异常"; }
        finally {
            if (c!=null) {
                job.requests.remove(c);
                try { c.disconnect(); } catch (RuntimeException ignored) {}
            }
        }
    }
    static byte[] prefix(InputStream stream,AtomicBoolean cancelled,long start) throws IOException {
        byte[] buf=new byte[CAP];
        int off=0;
        while (off<CAP && !cancelled.get()) {
            if (SystemClock.elapsedRealtime()-start>8500) throw new SocketTimeoutException();
            int n=stream.read(buf,off,CAP-off);
            if (n<=0) break;
            off+=n;
        }
        return Arrays.copyOf(buf,off);
    }
}
