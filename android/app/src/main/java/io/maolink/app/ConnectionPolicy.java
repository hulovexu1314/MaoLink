package io.maolink.app;

import org.json.JSONObject;
import org.json.JSONArray;
import java.util.LinkedHashSet;
import java.util.Set;

// Strict protection temporarily overrides routing preferences. Never write those
// overrides into the saved preferences when changing an unrelated option.
final class ConnectionPolicy {
    private ConnectionPolicy() {}
    static boolean concord(JSONObject state) {
        return state.optBoolean("developerOptions",false) && "concord".equals(state.optString("coreBackend",""));
    }
    static boolean strict(JSONObject state) {
        return !state.optBoolean("allowDirectFallback",false);
    }
    static boolean vpn(JSONObject state) {
        return strict(state) || state.optBoolean("vpn",true);
    }
    static String mode(JSONObject state) {
        return strict(state) ? "global" : state.optString("mode","rule");
    }
    static boolean directTarget(String node) {
        return "DIRECT".equals(node) || "COMPATIBLE".equals(node) || "PASS".equals(node) || "PASS-RULE".equals(node);
    }
    static boolean systemReady(int sdk,boolean alwaysOn,boolean lockdown) {
        return sdk>=29 && alwaysOn && lockdown;
    }
    static boolean sameTileRequest(int expected,int current,long atClick,long revision,
                                   Profile selected,Profile active) {
        return expected==current && atClick==revision && selected==active &&
                (expected==App.ON || expected==App.OFF);
    }
    static String protectionError(JSONObject state,int sdk,boolean alwaysOn,boolean lockdown) {
        if (strict(state) && !systemReady(sdk,alwaysOn,lockdown))
            return "系统 VPN 锁定未就绪，已停止连接";
        if (lockdown && !"all".equals(applicationMode(state)))
            return "系统 VPN 已锁定，请将按应用代理设为全部应用";
        return "";
    }
    static String applicationMode(JSONObject state) {
        String mode=state.optString("applicationMode","all");
        if (!mode.equals("all") && !mode.equals("include") && !mode.equals("exclude"))
            throw new IllegalArgumentException("按应用代理模式无效，请重新选择");
        return mode;
    }
    static Set<String> applications(JSONObject state,String self,int sdk,boolean tunnel,boolean locked) {
        Set<String> names=new LinkedHashSet<>();
        if ("all".equals(applicationMode(state))) return names;
        if (strict(state) || locked)
            throw new IllegalArgumentException("严格保护或系统 VPN 锁定下，请将按应用代理设为全部应用");
        if (sdk<29 || !tunnel)
            throw new IllegalArgumentException("按应用代理需要 Android 10 及以上和 VPN 模式");
        JSONArray list=state.optJSONArray("applicationPackages");
        if (list==null || list.length()==0)
            throw new IllegalArgumentException("请选择至少一个应用，或切回全部应用");
        for (int i=0;i<list.length();i++) {
            String name=list.optString(i);
            if (!(list.opt(i) instanceof String) || name.equals(self) || name.length()>255 ||
                    !name.matches("[a-zA-Z][a-zA-Z0-9_]*(\\.[a-zA-Z][a-zA-Z0-9_]*)*"))
                throw new IllegalArgumentException("列表含有无效应用，请重新选择");
            names.add(name);
        }
        return names;
    }
}
