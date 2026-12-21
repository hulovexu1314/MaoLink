package io.maolink.app;

import android.content.Context;
import java.io.File;
import org.json.JSONObject;
import static io.maolink.app.Util.object;

// Compile-time adapter for the packaged engine and its local controller.
// Keep VPN descriptors and process ownership in Core and the JNI launcher.
final class CoreBackend {
    private CoreBackend() {}
    static String executable(Context app) {
        return new File(app.getApplicationInfo().nativeLibraryDir,"libmihomo.so").getAbsolutePath();
    }
    static JSONObject configuration(byte[] profile, JSONObject settings) throws Exception {
        return Native.runtime(profile,settings);
    }
    static boolean matches(JSONObject active,int port,boolean vpn) {
        return active.optInt("mixed-port",-1)==port && (!vpn || object(active,"tun").optBoolean("enable"));
    }
}
