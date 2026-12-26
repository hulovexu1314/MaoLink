package io.maolink.app;

import java.nio.ByteBuffer;
import java.security.GeneralSecurityException;
import java.util.Arrays;
import javax.crypto.Cipher;
import javax.crypto.spec.GCMParameterSpec;
import javax.crypto.spec.SecretKeySpec;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;
import static io.maolink.app.Util.*;

final class Native {
    static { System.loadLibrary("maolink"); }
    private static native byte[] transform(int op, byte[] input, byte[] options);
    static native int launch(String binary, String directory, byte[] data, int tunnelFd, boolean validate);
    static native int concordReady(int pid, boolean vpn);
    static native int status(int pid, boolean stop);
    static native boolean switchMode(int pid, int mode);
    static JSONArray probeTargets() throws org.json.JSONException {
        return new JSONArray(str(transform(48,null,null)));
    }
    static String probeVerdict(int id,int code,byte[] sample,String redirect) {
        return str(transform(49,sample,bytes(obj("id",id,"code",code,"redirect",redirect==null?"":redirect))));
    }

    static byte[] parse(byte[] input, boolean nodesOnly) {
        return transform(0, input, bytes(obj("nodesOnly", nodesOnly)));
    }
    static byte[] merge(byte[] normalizedProfiles) {
        return transform(80,normalizedProfiles,null);
    }
    static byte[] accountProfile(JSONObject response, String session) {
        byte[] token=bytes(session), reply=bytes(response);
        try { return transform(5,reply,token); }
        finally { Arrays.fill(token,(byte)0); Arrays.fill(reply,(byte)0); }
    }
    // Invoked synchronously by the shared account client. Buffers belong to
    // the native caller and are used only for this authenticated operation.
    private static int openAuthenticated(byte[] key, byte[] nonce, byte[] header,
                                         ByteBuffer sealed, ByteBuffer result) {
        byte[] input=new byte[sealed.remaining()], plain=null;
        try {
            Cipher cipher=Cipher.getInstance("AES/GCM/NoPadding");
            cipher.init(Cipher.DECRYPT_MODE,new SecretKeySpec(key,"AES"),new GCMParameterSpec(128,nonce));
            cipher.updateAAD(header);
            // Older Android providers split direct buffers into small chunks
            // and can reject a valid message when all output arrives at once.
            // Let the provider size the authenticated result in a single call.
            sealed.get(input);
            plain=cipher.doFinal(input);
            if (plain.length!=result.remaining()) return -1;
            result.put(plain);
            return plain.length;
        } catch (GeneralSecurityException | RuntimeException invalid) {
            return -1;
        } finally {
            Arrays.fill(input,(byte)0);
            if (plain!=null) Arrays.fill(plain,(byte)0);
            Arrays.fill(key,(byte)0);
        }
    }
    static JSONObject runtime(byte[] config, JSONObject options) throws Exception {
        return json(transform(1, config, bytes(options)));
    }
    static JSONObject automaticChoices(byte[] config, java.util.Set<String> excluded) throws Exception {
        return json(transform(6,config,bytes(new JSONArray(excluded))));
    }
    static JSONObject health(byte[] history, JSONObject request) throws Exception {
        return json(transform(71,history,bytes(request)));
    }
    static JSONObject policy(JSONObject policy) throws Exception {
        return json(transform(2, bytes(policy), null));
    }
    static JSONArray serviceCatalog() throws JSONException {
        return new JSONArray(str(transform(17,null,null)));
    }
    static byte[] export(byte[] config, int format) {
        return transform(3, config, bytes(obj("format", format)));
    }
    static int[] exportFormats(byte[] config) throws Exception {
        JSONArray supported = new JSONArray(str(transform(4, config, null)));
        int[] result = new int[supported.length()];
        for (int i=0;i<result.length;i++) result[i]=supported.getInt(i);
        if (result.length==0) throw new IllegalArgumentException("这份订阅没有可完整导出的格式");
        return result;
    }
    private Native() {}
}
