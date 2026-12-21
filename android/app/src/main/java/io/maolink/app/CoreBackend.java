package io.maolink.app;

import android.content.Context;
import java.io.File;
import org.json.JSONObject;
import static io.maolink.app.Util.object;

// Both engines come from the APK. Only an explicit developer selection enables Concord.
// Keep VPN descriptors and process ownership in Core and the JNI launcher.
final class CoreBackend {
    private CoreBackend() {}
    static final String CONCORD = "v0.1.1+3";
    static String label(JSONObject state) {
        return ConnectionPolicy.concord(state) ? "Concord "+CONCORD : "Mihomo "+Util.ENGINE;
    }
    static String executable(Context app, boolean concord) {
        return new File(app.getApplicationInfo().nativeLibraryDir,concord?"libconcord.so":"libmihomo.so").getAbsolutePath();
    }
    static JSONObject configuration(byte[] profile, JSONObject settings) throws Exception {
        return Native.runtime(profile,settings);
    }
    static boolean matches(JSONObject active,int port,boolean vpn,boolean inheritedTun) {
        // A platform-owned TUN is confirmed by the process over its private socket.
        return active.optInt("mixed-port",-1)==port && (!vpn || inheritedTun || object(active,"tun").optBoolean("enable"));
    }
}
