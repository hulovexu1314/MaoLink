package io.maolink.app;

import android.content.Context;
import android.net.Uri;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;
import java.io.*;
import java.net.*;
import java.nio.charset.StandardCharsets;
import java.text.SimpleDateFormat;
import java.util.*;
import java.util.concurrent.TimeUnit;
import javax.net.ssl.HttpsURLConnection;

final class Util {
    private Util() {}
    static final int LIMIT = 12 * 1024 * 1024;
    static final String VERSION = "2.7.0", ENGINE = "v1.19.35";
    static final String[] MODES = {"rule", "global", "direct"};
    static final String[] MODE_NAMES = {"规则", "全局", "直连"};
    static final String[] EXPORTS = {"Mihomo YAML", "节点链接 TXT", "Base64 TXT", "sing-box JSON"};

    static JSONObject obj(Object... values) { return set(new JSONObject(), values); }
    static JSONObject set(JSONObject object, Object... values) {
        try {
            for (int i = 0; i < values.length; i += 2) object.put((String)values[i], values[i+1]);
            return object;
        } catch (JSONException ex) { throw new IllegalArgumentException("设置的内容无效"); }
    }
    static JSONObject object(JSONObject parent, String key) {
        JSONObject o = parent.optJSONObject(key);
        return o == null ? obj() : o;
    }
    static JSONArray array(JSONObject parent, String key) {
        JSONArray o = parent.optJSONArray(key);
        return o == null ? new JSONArray() : o;
    }
    static JSONObject copy(JSONObject src) {
        try { return new JSONObject(src.toString()); }
        catch (JSONException ex) { throw new IllegalStateException("无法读取配置"); }
    }
    static JSONObject json(byte[] data) throws JSONException { return new JSONObject(str(data)); }
    static byte[] bytes(Object value) { return value.toString().getBytes(StandardCharsets.UTF_8); }
    static String str(byte[] value) { return new String(value, StandardCharsets.UTF_8); }
    static byte[] read(InputStream stream, int limit) throws IOException {
        if (stream == null) throw new IOException("No stream");
        try (InputStream in = stream; ByteArrayOutputStream out = new ByteArrayOutputStream()) {
            byte[] chunk = new byte[16384];
            for (int count; (count = in.read(chunk)) != -1;) {
                if (out.size() + count > limit) throw new IllegalArgumentException("输入超出大小限制");
                out.write(chunk, 0, count);
            }
            return out.toByteArray();
        }
    }
    static byte[] asset(Context c, String name) throws IOException { return read(c.getAssets().open(name), LIMIT); }
    static int index(String[] options, String s) { return Math.max(0, Arrays.asList(options).indexOf(s)); }
    static String fmt(long count) {
        double size = Math.max(0, count);
        int unit = 0;
        while (size >= 1024 && unit < 4) { size /= 1024; ++unit; }
        return String.format(Locale.ROOT, size < 100 && unit > 0 ? "%.1f %s" : "%.0f %s", size,
                new String[]{"B","KB","MB","GB","TB"}[unit]);
    }
    static String duration(long seconds) {
        return String.format(Locale.ROOT, "%02d:%02d:%02d", seconds / 3600, seconds / 60 % 60, seconds % 60);
    }
    static String date(String format, long time) {
        return new SimpleDateFormat(format, Locale.ROOT).format(new Date(time));
    }
    static String shortDate(long time) { return time == 0 ? "—" : date("MM-dd HH:mm",time); }
    static String clock(int min) { return String.format(Locale.ROOT, "%02d:%02d", min / 60, min % 60); }
    static String id() { return UUID.randomUUID().toString().replace("-", ""); }
    static boolean expired(long start, long hours) {
        return hours > 0 && System.currentTimeMillis() - start >= TimeUnit.HOURS.toMillis(hours);
    }
    static int port(String value, int min) {
        int p = 0;
        try { p = Integer.parseInt(value); } catch (NumberFormatException ignored) {}
        if (p < min || p > 65535) throw new IllegalArgumentException("端口范围 " + min + " – 65535");
        return p;
    }
    static String message(Throwable e) {
        // Only application-owned validation errors may contain UI text.
        if (e instanceof IllegalArgumentException && e.getMessage() != null) {
            String m = e.getMessage();
            if (m.length() <= 240 && m.matches("(?s).*[\u4e00-\u9fa5].*") &&
                    !m.matches("(?is).*(://|token|secret|password|@|[a-z0-9_-]{32}).*")) return m;
        }
        if (e instanceof SecurityException) return "权限不足，请重新授权后再试";
        if (e instanceof SocketTimeoutException) return "请求超时，请检查网络";
        if (e instanceof IOException) return "无法读取文件或连接服务，请检查来源和网络";
        return "操作未完成，请检查配置后重试";
    }
    static URL https(String value) {
        try {
            if (value.length() > 4096 || value.contains("\\") || value.matches("(?s).*\\s.*"))
                throw new MalformedURLException();
            URI uri = new URI(value);
            if (!"https".equalsIgnoreCase(uri.getScheme()) || uri.getHost() == null ||
                    uri.getRawUserInfo() != null || uri.getRawFragment() != null ||
                    uri.getPort() == 0 || uri.getPort() > 65535)
                throw new MalformedURLException();
            String h = uri.getHost().toLowerCase(Locale.ROOT);
            if (!h.contains(".") || h.endsWith(".") || h.endsWith(".local") || h.endsWith(".internal") ||
                    h.endsWith(".localhost") || h.matches("^[0-9.]+$") && !isPublic(InetAddress.getByName(h)))
                throw new MalformedURLException();
            return uri.toURL();
        } catch (Exception e) { throw new IllegalArgumentException("请使用有效的公网 HTTPS 地址"); }
    }
    static boolean isPublic(InetAddress ip) {
        return !(ip.isLoopbackAddress() || ip.isLinkLocalAddress() || ip.isSiteLocalAddress() ||
                ip.isAnyLocalAddress() || ip.isMulticastAddress() ||
                (ip instanceof Inet6Address && (ip.getAddress()[0] & 254) == 252));
    }
    static void checkHost(URL url) throws IOException {
        for (InetAddress ip : InetAddress.getAllByName(url.getHost()))
            if (!isPublic(ip)) throw new IllegalArgumentException("无法访问私有网络地址");
    }
    static byte[] request(URL address, Map<String,String> headers, String form, int timeout, int limit) throws IOException {
        return request(address,headers,form,timeout,limit,null);
    }
    static byte[] request(URL address, Map<String,String> headers, String form, int timeout, int limit,
                          JSONObject subscription) throws IOException {
        checkHost(address);
        HttpsURLConnection c = (HttpsURLConnection)address.openConnection(Proxy.NO_PROXY);
        try {
            c.setInstanceFollowRedirects(false);
            c.setUseCaches(false);
            c.setConnectTimeout(timeout); c.setReadTimeout(timeout);
            c.setRequestProperty("User-Agent", "MaoLink/2");
            if (headers != null) for (Map.Entry<String,String> header : headers.entrySet())
                c.setRequestProperty(header.getKey(),header.getValue());
            if (form != null) {
                byte[] body = bytes(form);
                c.setDoOutput(true);
                c.setRequestMethod("POST");
                c.setRequestProperty("Content-Type","application/x-www-form-urlencoded; charset=UTF-8");
                c.setFixedLengthStreamingMode(body.length);
                try (OutputStream out = c.getOutputStream()) { out.write(body); }
                Arrays.fill(body, (byte)0);
            }
            return readResponse(c,limit,subscription);
        } finally { c.disconnect(); }
    }
    static byte[] readResponse(HttpsURLConnection c,int limit,JSONObject subscription) throws IOException {
        int code=c.getResponseCode();
        if (code>=300 && code<400) throw new IllegalArgumentException("服务返回跳转，请核对最终 HTTPS 地址");
        if (code<200 || code>=300) throw new IllegalArgumentException("服务请求失败 · HTTP "+code);
        byte[] content=read(c.getInputStream(),limit);
        if (subscription!=null) set(subscription,"usage",PlanUsage.parse(c.getHeaderField("Subscription-Userinfo")));
        return content;
    }
    static byte[] download(String url) throws IOException { return request(https(url), null, null, 15000, LIMIT); }
    static Proxy localProxy(int port) {
        return new Proxy(Proxy.Type.HTTP, new InetSocketAddress("127.0.0.1",port));
    }
    static String endpoint(int p) { return "127.0.0.1:" + p; }
    static String safeName(String s) {
        s = s.trim();
        if (s.length() > 64 || s.contains("://") || s.matches("(?s).*[\\x00-\\x1f].*"))
            throw new IllegalArgumentException("名称请使用 64 个字符以内的普通文本");
        return s;
    }
    static String text(JSONObject data, String... keys) {
        for (String key : keys) {
            Object a = data.opt(key);
            if (!(a instanceof String) && !(a instanceof Number)) continue;
            String s = a.toString().trim();
            if (!s.isEmpty() && s.length() <= 320 && !s.contains("://")) return s;
        }
        return "";
    }
    static String form(Object... args) {
        StringBuilder out = new StringBuilder();
        for (int i = 0; i < args.length; i += 2) {
            if (args[i+1] == null) continue;
            if (out.length() > 0) out.append('&');
            out.append(args[i]).append('=').append(Uri.encode(args[i+1].toString()));
        }
        return out.toString();
    }
}
