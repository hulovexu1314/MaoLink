package io.maolink.app;

import java.net.URL;
import java.util.*;
import org.json.JSONArray;
import org.json.JSONObject;
import static io.maolink.app.Util.*;

final class Account {
    private static final String API="api/v1/app/", CONTRACT="5.6.3";
    private static final String[] DISCOVERY = {
            "https://maomaoyunapp.oss-cn-beijing.aliyuncs.com/android.txt",
            "https://maomaoyunapp1.oss-cn-beijing.aliyuncs.com/android.txt",
            "https://api.maomaooss.com/android.txt"};
    static String base(String value) {
        URL endpoint = https(value.trim());
        if (endpoint.getQuery()!=null || endpoint.getPath().contains("..") || endpoint.getPath().contains("%"))
            throw new IllegalArgumentException("请输入服务商的 HTTPS 根地址");
        return endpoint.toString().replaceFirst("/+$","")+"/";
    }
    static String discover() {
        Set<String> tried = new HashSet<>();
        for (String source : DISCOVERY) try {
            JSONObject doc = json(request(https(source+"?time="+System.currentTimeMillis()),null,null,4800,65536));
            JSONArray urls = array(doc.has("url")?doc:object(doc,"data"),"url");
            for (int i=0;i<Math.min(8,urls.length()) && tried.size()<10;i++) try {
                String candidate = base(urls.getString(i));
                if (!tried.add(candidate)) continue;
                JSONObject info = json(request(https(candidate+API+"config?time="+System.currentTimeMillis()),
                        null,null,4200,524288));
                if (!info.isNull("data") && !"false".equals(info.optString("data"))) return candidate;
            } catch (Exception ignored) {}
        } catch (Exception ignored) {}
        throw new IllegalArgumentException("未找到可用服务，请手动填写服务商的 HTTPS 根地址");
    }
    private final String root;
    private final Set<String> secrets = new HashSet<>();
    private String token;
    private final JSONObject info;
    private String subscription="", profileIssue="", loadedFrom="";
    Account(JSONObject session) {
        root = base(session.optString("origin"));
        token = session.optString("token");
        info = copy(object(session,"account"));
        if (!token.isEmpty()) secrets.add(token);
    }
    static JSONObject data(JSONObject reply) {
        JSONObject o = reply.optJSONObject("data");
        return o != null ? o : reply;
    }
    static JSONArray rows(JSONObject reply) {
        JSONArray list = reply.optJSONArray("data");
        if (list != null) return list;
        JSONObject data = data(reply);
        for (String key : new String[]{"list","items","data","devices","notices","plans","orders","history","codes"}) {
            if (data.optJSONArray(key)!=null) return data.optJSONArray(key);
        }
        return new JSONArray();
    }
    private JSONObject call(String route, String fields) throws Exception {
        Map<String,String> headers = new HashMap<>();
        headers.put("Accept","application/json, text/plain, */*");
        headers.put("X-App-Version",CONTRACT);
        if (route.startsWith("profile?")) headers.put("X-Profile-Version","2");
        JSONObject reply = json(request(https(root+API+route),headers,fields,13000,LIMIT));
        if (!reply.isNull("status") && !reply.optString("status").matches("true|1|success|200") ||
                !reply.optBoolean("success",true) || !reply.isNull("error") && !reply.optString("error").matches("false|0|"))
            throw new IllegalArgumentException("服务未接受请求，请检查账号、验证码或登录状态");
        return reply;
    }
    private static String field(JSONObject reply, String... names) {
        for (JSONObject item : new JSONObject[]{data(reply),reply}) {
            for (String name : names) {
                if (!(item.opt(name) instanceof String)) continue;
                String value = item.optString(name);
                if (value.length()>0 && value.length()<=16000 && !value.contains("\0")) return value;
            }
        }
        return "";
    }
    private void label(String key, String value) {
        if (!value.isEmpty() && !containsSecret(value)) set(info,key,value);
    }
    private boolean containsSecret(String source) {
        for (String secret : secrets)
            if (!secret.isEmpty() && (source.equals(secret) || secret.length()>=8 && source.contains(secret))) return true;
        return false;
    }
    private JSONObject accept(JSONObject reply,boolean profile) {
        for (String name : new String[]{"token","usertoken","access_token","auth_data","authorization","secret","password"}) {
            String secret = field(reply,name);
            if (!secret.isEmpty()) secrets.add(secret);
        }
        String url = field(reply,"subscribe_url","subscription_url","subscribeUrl","subscriptionUrl","subUrl","sub_url","clash_url");
        if (!url.isEmpty()) subscription = url;
        // As on desktop, only login and sync may rotate the session. A field
        // inside a profile must never change the identity used to read it.
        if (profile) return reply;
        String rotated = field(reply,"token");
        if (!rotated.isEmpty()) token = rotated;
        JSONObject payload = data(reply);
        label("plan",text(object(payload,"plan"),"name"));
        label("plan",text(payload,"planName","plan_name"));
        label("expires",text(payload,"expired","expired_at"));
        String used=text(payload,"useTf","usedTraffic"), left=text(payload,"residue");
        String percent=text(payload,"tfPercentage");
        if (!used.isEmpty() || !left.isEmpty() || !percent.isEmpty()) {
            for (String key:new String[]{"used","left","percent","reset","days"}) info.remove(key);
            label("used",used);
            label("left",left);
            label("percent",percent);
            if (info.has("used") || info.has("left") || info.has("percent"))
                set(info,"usageAt",System.currentTimeMillis());
        }
        label("total",text(payload,"transfer_enable"));
        label("reset",text(payload,"next_reset_at","reset_at","next_reset_time","reset_time"));
        label("days",text(payload,"days"));
        label("primary",text(payload,"clash_group_name"));
        return reply;
    }
    JSONObject refreshUsage() throws Exception {
        if (token.isEmpty()) throw new IllegalArgumentException("请先登录");
        return accept(call("appsync?time="+System.currentTimeMillis(),form("token",token,"v",CONTRACT)),false);
    }
    byte[] sync(String email, String password) throws Exception {
        JSONObject login=null, sync=null, profile=null;
        if (!email.isEmpty()) {
            secrets.add(password);
            login=accept(call("applogin?time="+System.currentTimeMillis(),
                    form("email",email,"password",password,"v",CONTRACT)),false);
        }
        if (token.isEmpty()) throw new IllegalArgumentException("未取得有效登录凭据，请检查登录信息");
        try {
            sync=refreshUsage();
        } catch (Exception failure) {
            if (login==null) {
                profileIssue=requestIssue("账号同步",failure);
                return null;
            }
        }
        try {
            profile=accept(call("profile?time="+System.currentTimeMillis(),form("token",token)),true);
        } catch (Exception failure) {
            profileIssue=requestIssue("配置请求",failure);
        }
        // Choose one whole, validated document, in order of preference.
        // Never combine groups, DNS or nodes across responses.
        if (profile!=null) {
            byte[] config=null;
            try { config=Native.accountProfile(profile,token); }
            catch (IllegalArgumentException invalid) { profileIssue=profileError(profile,invalid); }
            if (config!=null) return checked(config,"账号配置");
        }
        for (JSONObject doc : new JSONObject[]{sync,login}) {
            if (doc==null) continue;
            byte[] result;
            try { result=Native.parse(bytes(doc),false); }
            catch (IllegalArgumentException unsupported) {
                if (profileIssue.isEmpty()) profileIssue=profileError(doc,unsupported);
                continue;
            }
            return checked(result,doc==sync?"账号同步":"登录配置");
        }
        if (!subscription.isEmpty()) {
            URL source=https(root), dest;
            try { dest=https(subscription); }
            catch (IllegalArgumentException invalid) {
                profileIssue="服务返回的订阅地址无效，请核对账号服务地址";
                return null;
            }
            if (!source.getHost().equalsIgnoreCase(dest.getHost()) ||
                    (source.getPort()<0 ? 443 : source.getPort()) != (dest.getPort()<0 ? 443 : dest.getPort()) ||
                    dest.getPath().length()<2) {
                profileIssue="服务返回了其他来源的订阅，请核对后手动添加";
                return null;
            }
            byte[] config;
            try { config=Native.parse(download(subscription),false); }
            catch (Exception invalid) {
                profileIssue="同源订阅下载或解析失败，请检查网络后重试";
                return null;
            }
            return checked(config,"同源订阅");
        }
        if (profileIssue.isEmpty()) profileIssue="服务未返回节点，请检查套餐后再同步";
        return null;
    }
    private static String requestIssue(String stage,Exception failure) {
        if (failure instanceof java.net.SocketTimeoutException) return stage+"超时，请检查网络后重试";
        if (failure instanceof java.io.IOException) return stage+"失败，请检查服务地址和网络";
        if (failure instanceof org.json.JSONException) return stage+"返回内容异常，请稍后重试";
        return stage+"未获服务端接受，请重新登录或检查套餐";
    }
    private static String profileError(JSONObject doc,IllegalArgumentException failure) {
        String error=message(failure);
        if (error.contains("预览")) return "服务仅返回节点预览，缺少连接参数，请检查套餐";
        if (error.contains("mm2") || error.contains("配置验证失败"))
            return "账号配置验证失败，请重新同步。若仍失败，请退出账号后重新登录";
        if (error.contains("提供器")) return "配置缺少可用的内嵌节点，请检查订阅格式";
        if (error.contains("规则") || error.contains("分流") || error.contains("代理组"))
            return "配置中的代理组或分流规则无法加载，请检查配置";
        Object field=data(doc).opt("profile");
        if (field==null || field==JSONObject.NULL || field.toString().trim().isEmpty())
            return "服务未返回节点配置，请检查套餐后再同步";
        return "已收到配置，但未找到可用节点，请核对配置格式或节点参数";
    }
    private boolean includesCredential(Object value,boolean names) {
        if (value instanceof String) return containsSecret((String)value);
        if (value instanceof JSONArray) {
            JSONArray list=(JSONArray)value;
            for (int i=0;i<list.length();i++) if (includesCredential(list.opt(i),false)) return true;
        } else if (value instanceof JSONObject) {
            JSONObject object=(JSONObject)value;
            for (Iterator<String> it=object.keys();it.hasNext();) {
                String key=it.next();
                if (names && containsSecret(key) ||
                        includesCredential(object.opt(key),key.endsWith("-providers") || key.equals("sub-rules"))) return true;
            }
        }
        return false;
    }
    private byte[] checked(byte[] result,String source) throws Exception {
        if (includesCredential(json(result),false)) {
            Arrays.fill(result,(byte)0);
            profileIssue="配置中含有账号凭据，已停止导入";
            return null;
        }
        profileIssue="";
        loadedFrom=source;
        return result;
    }
    JSONObject metadata() {
        return obj("origin",root,"token",token,"account",info,"primary",info.optString("primary"),
                "profileIssue",profileIssue,"loadedFrom",loadedFrom);
    }
    void verification(String email) throws Exception { call("appsendEmailVerify",form("email",email)); }
    void register(boolean reset, String email, String password, String code, String invite) throws Exception {
        if (reset) call("appforget",form("email",email,"email_code",code,"password",password));
        else call("appregister",form("email",email,"password",password,"email_code",code,"invite_code",invite.isEmpty()?null:invite));
    }
    JSONObject service(String route, String identifier) throws Exception {
        if (token.isEmpty()) throw new IllegalArgumentException("请先登录");
        switch (route) {
            case "devices": return call("device/list",form("token",token));
            case "history": return call("device/history",form("token",token,"id",identifier));
            case "kick": return call("device/kick",form("token",token,"id",identifier));
            case "plans": return call("appshop",null);
            case "notice": return call("appnotice?_time="+System.currentTimeMillis(),null);
            case "orders": return call("orderfetch?"+form("token",token),null);
            case "invites": return call("appinvite",form("token",token));
            default: throw new IllegalArgumentException("未知账号服务");
        }
    }
}
