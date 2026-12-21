package io.maolink.app;

import org.json.JSONObject;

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
}
