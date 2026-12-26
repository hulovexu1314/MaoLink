package io.maolink.app;

import android.net.ConnectivityManager;
import android.net.LinkProperties;
import android.net.Network;
import android.net.NetworkCapabilities;
import android.net.RouteInfo;
import org.json.JSONArray;
import org.json.JSONObject;
import java.util.Arrays;
import static io.maolink.app.Profile.active;
import static io.maolink.app.Util.*;

// App.worker owns the store. The UI sees only an immutable snapshot, never
// the record keys or the details of any other subscription or network.
final class NodeHealth {
    static final class Link {
        final String scope;
        final long handle;
        Link(String scope,long handle) { this.scope=scope; this.handle=handle; }
        boolean same(Link other) { return other!=null && handle==other.handle && scope.equals(other.scope); }
        boolean offline() { return scope.equals("offline"); }
    }

    // Ignore our VPN network and avoid requesting location/SSID access. A
    // network handle detects handovers but is not stable across reboots.
    @SuppressWarnings("deprecation")
    static Link link(App app) {
        try {
            ConnectivityManager cm=app.getSystemService(ConnectivityManager.class);
            Network active=cm.getActiveNetwork();
            Link result=new Link("offline",0);
            int highest=-1;
            for (Network n : cm.getAllNetworks()) {
                NetworkCapabilities c=cm.getNetworkCapabilities(n);
                if (c==null || !c.hasCapability(NetworkCapabilities.NET_CAPABILITY_INTERNET) ||
                        !c.hasCapability(NetworkCapabilities.NET_CAPABILITY_NOT_VPN)) continue;
                int type=c.hasTransport(NetworkCapabilities.TRANSPORT_ETHERNET) ? 3 :
                        c.hasTransport(NetworkCapabilities.TRANSPORT_WIFI) ? 2 :
                        c.hasTransport(NetworkCapabilities.TRANSPORT_CELLULAR) ? 1 : 0;
                int rank=type+(n.equals(active)?16:0)+(c.hasCapability(NetworkCapabilities.NET_CAPABILITY_VALIDATED)?8:0);
                if (rank<=highest) continue;
                LinkProperties p=cm.getLinkProperties(n);
                String key="network/"+type;
                if (p!=null) {
                    key+="/"+p.getInterfaceName();
                    for (RouteInfo r:p.getRoutes())
                        if (r.isDefaultRoute() && r.getGateway()!=null) key+="/"+r.getGateway().getHostAddress();
                }
                result=new Link(key,n.getNetworkHandle());
                highest=rank;
            }
            // With always-on lockdown the physical network may be hidden.
            // Android still exposes its transport on the active VPN.
            if (result.offline() && active!=null) {
                NetworkCapabilities c=cm.getNetworkCapabilities(active);
                if (c!=null && c.hasTransport(NetworkCapabilities.TRANSPORT_VPN)) {
                    String scope=c.hasTransport(NetworkCapabilities.TRANSPORT_WIFI) ? "vpn/wifi" :
                            c.hasTransport(NetworkCapabilities.TRANSPORT_CELLULAR) ? "vpn/mobile" : "vpn";
                    return new Link(scope,active.getNetworkHandle());
                }
            }
            return result;
        } catch (RuntimeException unavailable) {
            return new Link("unknown",0);
        }
    }

    private byte[] history;
    private boolean blocked;
    static final class Snapshot {
        private final Profile owner;
        private final JSONObject nodes;
        Snapshot(Profile owner,JSONObject nodes) { this.owner=owner; this.nodes=nodes; }
        JSONObject metrics(Profile profile,String name) {
            return owner==profile ? nodes.optJSONObject(name) : null;
        }
        int order(Profile profile,String name) {
            JSONObject m=metrics(profile,name);
            int score=m!=null ? m.optInt("score",-1) : -1;
            if (score<0) return Integer.MAX_VALUE;
            int typical=m.optInt("median");
            return (100-score)*65536+(typical>0?typical:65535);
        }
    }
    private volatile Snapshot current=new Snapshot(null,obj());
    Snapshot snapshot() { return current; }
    volatile String reason="";
    int score(Profile profile,String name) {
        JSONObject m=current.metrics(profile,name);
        return m!=null ? m.optInt("score",-1) : -1;
    }
    void invalidate() {
        current=new Snapshot(null,obj());
        reason="";
    }
    void clear(App app) throws Exception {
        byte[] empty=bytes("{}");
        app.vault.save("health",empty);
        history=empty;
        blocked=false;
        invalidate();
    }
    JSONObject evaluate(App app,Link link,JSONObject round,boolean smart,boolean retry,String initial) throws Exception {
        Profile profile=app.profile;
        JSONObject sub=active(app.state);
        JSONArray scope=new JSONArray().put(sub.optString("id")).put(link.scope).put(app.state.optBoolean("unified",true));
        JSONObject request=obj("now",System.currentTimeMillis()/1000,"scope",scope,"endpoints",profile.endpoints,
                "round",round,"smart",smart,"level",sub.optInt("smartLevel",1),"confirmed",retry,"current",initial);
        JSONObject report;
        try {
            if (history==null) history=app.vault.get("health");
            report=Native.health(history,request);
        } catch (Exception damaged) {
            // Keep any unreadable ciphertext untouched until explicitly cleared.
            blocked=true;
            app.log(2,"本机测速历史未能读取，清空历史后可恢复保存");
            report=Native.health(bytes("{}"),request);
        }
        byte[] next=bytes(report.getJSONObject("history"));
        if (!blocked && !Arrays.equals(history,next) && (history.length>2 ||
                report.getJSONObject("history").getJSONObject("records").length()>0)) {
            try { app.vault.save("health",next); }
            catch (Exception failed) { app.log(2,"本机测速历史保存失败"); app.toast("节点健康度保存失败"); }
        }
        history=next;
        current=new Snapshot(profile,report.getJSONObject("nodes"));
        if (round.length()>0) reason=report.optString("reason")+(blocked?" · 历史无法保存":"");
        return report;
    }
    String detail(Profile profile,String name) {
        JSONObject m=current.metrics(profile,name);
        String footer="\n\n仅保存在本机，按网络、订阅和测速方式区分。每个节点 30 秒内只记录一次。";
        if (m==null) return "暂无记录，请先测速。满 3 次后显示评分。"+footer;
        JSONArray trend=array(m,"trend");
        StringBuilder daily=new StringBuilder();
        for (int d=0;d<trend.length();d++) {
            if (d>0) daily.append(" · ");
            int value=trend.optInt(d,-1);
            daily.append(value<0?"—":value==0?"超时":String.valueOf(value));
        }
        boolean ok=m.optInt("ok")>0;
        return "健康度  "+(m.optInt("score")<0?"满 3 次后评分":m.optInt("score")+" 分")+
                "\n可用率  "+m.optInt("uptime")+"%（"+m.optInt("ok")+" / "+m.optInt("count")+"）"+
                "\n中位延迟  "+(ok?m.optInt("median")+" ms":"—")+
                "\n波动（P90 − 中位数）  "+(ok?m.optInt("spread")+" ms":"—")+
                "\n飙升率  "+(ok?m.optInt("spikes")+"%":"—")+
                "\n\n每 24 小时中位延迟（从早到晚，毫秒）\n"+daily+
                "\n最近采样  "+shortDate(m.optLong("last")*1000)+
                "\n\n健康度按可用率扣除波动和飙升影响。"+footer;
    }
}
