package io.maolink.app;

import android.content.Context;
import android.net.ConnectivityManager;
import android.net.LinkProperties;
import android.net.Network;
import android.net.Uri;
import android.os.SystemClock;
import android.util.AtomicFile;
import org.json.JSONArray;
import org.json.JSONObject;
import java.io.*;
import java.net.*;
import java.util.*;
import java.util.concurrent.atomic.AtomicBoolean;
import static io.maolink.app.Util.*;

final class Core implements AutoCloseable {
    final String secret = id() + id();
    final int controller, port;
    final String via, landing;
    private final String initialGroup, initialChoice;
    final boolean vpn, concord;
    private int pid = -1;
    private final String executable;
    private final File home;
    private final byte[] config;
    private static final String PROBE = "https://www.gstatic.com/generate_204";

    private static File directory(Context app) throws IOException {
        File dir = new File(app.getNoBackupFilesDir(),"engine-" + VERSION);
        if (!dir.isDirectory() && !dir.mkdirs()) throw new IOException();
        for (String asset : new String[]{"Country.mmdb","geosite.dat"}) {
            AtomicFile f = new AtomicFile(new File(dir,asset));
            if (f.getBaseFile().length() > 1024) continue;
            FileOutputStream out = f.startWrite();
            try (InputStream in = app.getAssets().open("geo/" + asset)) {
                byte[] chunk = new byte[65536];
                for (int n; (n = in.read(chunk)) != -1;) out.write(chunk,0,n);
                f.finishWrite(out);
            } catch (IOException e) { f.failWrite(out); throw e; }
        }
        return dir;
    }
    static int unusedPort(int except) throws IOException {
        for (int i=0;i<4;i++) {
            try (ServerSocket socket = new ServerSocket(0,1,InetAddress.getByName("127.0.0.1"))) {
                if (socket.getLocalPort() != except) return socket.getLocalPort();
            }
        }
        throw new IOException();
    }
    static JSONArray systemDns(Context context, boolean ipv6) {
        LinkedHashSet<String> list = new LinkedHashSet<>();
        ConnectivityManager manager = context.getSystemService(ConnectivityManager.class);
        Network network = manager.getActiveNetwork();
        LinkProperties props = network == null ? null : manager.getLinkProperties(network);
        if (props != null) {
            for (InetAddress ip : props.getDnsServers()) {
                if (ip.isLoopbackAddress() || ip.isLinkLocalAddress() || (!ipv6 && ip instanceof Inet6Address)) continue;
                String address = ip.getHostAddress();
                if (!"172.19.0.2".equals(address) && !address.contains("%")) list.add(address);
            }
        }
        if (list.isEmpty()) { list.add("223.5.5.5"); list.add("1.1.1.1"); }
        return new JSONArray(list);
    }
    static JSONArray servers(String list, JSONArray fallback) {
        if (list.trim().isEmpty()) return fallback;
        JSONArray result = new JSONArray();
        for (String raw : list.split("[\\s,，]+")) {
            String value = raw.trim();
            if (value.isEmpty()) continue;
            if (value.equals("system")) {
                for (int i=0;i<fallback.length();i++) result.put(fallback.optString(i));
            } else {
                boolean valid = false;
                if (value.length() < 512 && !value.matches(".*[?#@\\\\].*")) {
                    if (value.startsWith("https://") || value.startsWith("tls://")) {
                        try {
                            URI addr = new URI(value);
                            valid = addr.getHost() != null && addr.getPort() != 0 && addr.getPort() < 65536 &&
                                    (value.startsWith("https:") || addr.getPath().isEmpty());
                        } catch (Exception ignored) {}
                    } else if (value.matches("[0-9.]+") || value.matches("[0-9a-fA-F:]+") && value.contains(":")) {
                        try {
                            InetAddress parsed = InetAddress.getByName(value);
                            valid = parsed instanceof Inet6Address || parsed.getHostAddress().equals(value);
                        } catch (Exception ignored) {}
                    }
                }
                if (!valid) throw new IllegalArgumentException("DNS 仅支持 IP、system、HTTPS 或 TLS 地址");
                result.put(value);
            }
            if (result.length() > 8) throw new IllegalArgumentException("每栏最多配置 8 个 DNS 地址");
        }
        if (result.length() == 0) throw new IllegalArgumentException("请输入 DNS 地址");
        return result;
    }
    Core(Context app, Profile profile, JSONObject state, JSONObject sub, boolean tunnel, boolean probes) throws Exception {
        vpn = tunnel;
        port = probes ? 0 : state.optInt("port",10090);
        controller = unusedPort(port);
        home = directory(app);
        concord = ConnectionPolicy.concord(state);
        executable = CoreBackend.executable(app,concord);
        boolean v6 = state.optBoolean("ipv6"), override = state.optBoolean("dnsOverride");
        JSONArray fallback = systemDns(app,v6);
        boolean protectedConnection = tunnel && ConnectionPolicy.strict(state);
        initialGroup = profile.group(sub);
        initialChoice = profile.runtimeChoice(initialGroup,profile.selected(sub,ConnectionPolicy.strict(state)));
        if (protectedConnection && !profile.strictSelectionAvailable(sub))
            throw new IllegalArgumentException("此组没有可用代理，请选择其他代理组");
        JSONObject settings = obj("vpn",vpn,"ipv6",v6,"mode",ConnectionPolicy.mode(state),
                "protectedConnection",protectedConnection,"concord",concord,"sdk",android.os.Build.VERSION.SDK_INT,
                "port",port,"controller",controller,"secret",secret,"bootstrap",fallback,
                "unified",state.optBoolean("unified",true),"dns",override ? servers(state.optString("dns"),fallback) : fallback,
                "group",initialGroup,"choice",initialChoice,"primary",sub.optString("primary"),
                "excluded",new JSONArray(profile.excluded(sub)),"policy",object(state,"policy"));
        if (override && !state.optString("nodeDns").trim().isEmpty())
            set(settings,"nodeDns",servers(state.optString("nodeDns"),fallback));
        JSONObject prepared = CoreBackend.configuration(profile.config,settings);
        via = prepared.optString("via"); landing = prepared.optString("landing");
        config = bytes(prepared.getString("config"));
    }
    void validate() throws Exception {
        final int child = Native.launch(executable,home.getAbsolutePath(),config,-1,true);
        if (child <= 0) throw new IllegalArgumentException("无法启动内置内核，请确认系统架构和安装包");
        try {
            for (int i=0;i<200;i++) {
                int status = Native.status(child,false);
                if (status == 0) return;
                if (status > 0) throw new IllegalArgumentException(concord
                        ? "Concord 未通过配置校验，已保留原设置。请核对节点和分流规则。"
                        : "内核未通过配置校验，请核对节点和分流规则");
                Thread.sleep(50);
            }
            throw new IllegalArgumentException("内核校验超时");
        } finally { Native.status(child,true); Arrays.fill(config,(byte)0); }
    }
    void start(int fd, AtomicBoolean cancelled) throws Exception {
        try {
            if (port > 0) try (ServerSocket test = new ServerSocket(port,1,InetAddress.getByName("127.0.0.1"))) {
                if (!test.isBound()) throw new IOException();
            } catch (IOException e) { throw new IllegalArgumentException("本地端口被占用，请在「设置管理 → 代理」修改本地代理端口"); }
            if (vpn != (fd>=0)) throw new IllegalArgumentException("系统未交付 VPN 通道，请重新授权");
            pid = Native.launch(executable,home.getAbsolutePath(),config,fd,false);
            if (pid <= 0) throw new IllegalArgumentException("无法启动内置内核");
            boolean accepted = false;
            long deadline = SystemClock.elapsedRealtime() + 10000;
            while (!cancelled.get() && SystemClock.elapsedRealtime() < deadline) {
                if (!alive()) throw new IllegalArgumentException(concord
                        ? "Concord 未能启动，请检查节点和网络选项，或切回 Mihomo"
                        : "内核未能启动，请检查节点和网络选项");
                if (concord && !accepted) {
                    int ready = Native.concordReady(pid,vpn);
                    if (ready<0) throw new IllegalArgumentException("Concord 未能确认连接方式");
                    if (ready==0) { Thread.sleep(50); continue; }
                    accepted = true;
                }
                try {
                    JSONObject state = call("GET","/configs",null,900);
                    if (CoreBackend.matches(state,port,vpn,accepted)) {
                        choose("GLOBAL",landing.isEmpty() ? initialGroup : landing);
                        if (!initialChoice.isEmpty()) choose(initialGroup,initialChoice);
                        if (!via.isEmpty()) choose(via,initialGroup);
                        return;
                    }
                } catch (IOException ignored) { /* Control socket isn't ready. */ }
                Thread.sleep(75);
            }
            throw new IllegalArgumentException(cancelled.get() ? "已取消连接" :
                    vpn ? "VPN 通道初始化失败，已断开" : "内核启动超时，已断开");
        } finally { Arrays.fill(config,(byte)0); }
    }
    JSONObject call(String method, String path, JSONObject body, int timeout) throws Exception {
        HttpURLConnection c = (HttpURLConnection)new URL("http://" + endpoint(controller) + path)
                .openConnection(Proxy.NO_PROXY);
        try {
            c.setInstanceFollowRedirects(false);
            c.setRequestMethod(method); c.setConnectTimeout(Math.min(1200,timeout)); c.setReadTimeout(timeout);
            c.setUseCaches(false);
            c.setRequestProperty("Authorization","Bearer " + secret);
            c.setRequestProperty("Connection","close");
            if (body != null) {
                byte[] data = bytes(body);
                c.setRequestProperty("Content-Type","application/json");
                c.setDoOutput(true); c.setFixedLengthStreamingMode(data.length);
                try (OutputStream out = c.getOutputStream()) { out.write(data); }
            }
            int status = c.getResponseCode();
            if (status < 200 || status >= 300) throw new IOException("Controller " + status);
            if (status == 204) return obj();
            byte[] data = read(c.getInputStream(), LIMIT);
            return data.length == 0 ? obj() : json(data);
        } finally { c.disconnect(); }
    }
    JSONObject snapshot() throws Exception { return call("GET","/connections",null,2500); }
    void disconnect(String target) throws Exception {
        call("DELETE","/connections" + (target.isEmpty() ? "" : "/" + Uri.encode(target)),null,2500);
    }
    synchronized void mode(String mode) {
        int index = Arrays.asList(MODES).indexOf(mode);
        if (index < 0 || pid <= 0 || !Native.switchMode(pid,index))
            throw new IllegalArgumentException("内核没有接受路由模式更改，请重连后再试");
    }
    void choose(String group, String choice) throws Exception {
        String path = "/proxies/" + Uri.encode(group);
        if (choice.isEmpty()) call("DELETE",path,null,2500);
        else call("PUT",path,obj("name",choice),2500);
    }
    static String selection(JSONObject selector,boolean automatic) {
        // "now" is a transient probe result for a URL-test group. Only
        // "fixed" distinguishes automatic selection from a manual pin.
        Object selected = selector.opt(automatic ? "fixed" : "now");
        if (!(selected instanceof String) || !automatic && ((String)selected).isEmpty())
            throw new IllegalArgumentException("无法读取代理组的当前选择");
        return (String)selected;
    }
    String selection(String group,boolean automatic) throws Exception {
        return selection(call("GET","/proxies/" + Uri.encode(group),null,2200),automatic);
    }
    String current(String group) throws Exception {
        return call("GET","/proxies/" + Uri.encode(group),null,2200).optString("now");
    }
    int delay(String node) {
        try {
            return call("GET","/proxies/" + Uri.encode(node) + "/delay?timeout=5000&url=" +
                    Uri.encode(PROBE),null,6500).optInt("delay",-1);
        } catch (Exception unavailable) { return -1; }
    }
    synchronized boolean alive() {
        if (pid > 0 && Native.status(pid,false) == -1) return true;
        pid = -1;
        return false;
    }
    @Override public synchronized void close() {
        if (pid > 0) Native.status(pid,true);
        pid = -1;
        Arrays.fill(config,(byte)0);
    }
}
