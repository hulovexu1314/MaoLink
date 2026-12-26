package io.maolink.app;

import static io.maolink.app.Util.*;
import static io.maolink.app.Profile.*;
import java.nio.file.*;
import java.util.*;
import java.util.concurrent.*;
import java.net.*;
import javax.net.ssl.HttpsURLConnection;
import java.io.*;
import org.json.*;

// JVM-only fixture. The native adapter normalizes synthetic nodes and merges
// snapshots. The engine double provides deterministic validation failure.
final class Core {
    static boolean reject;
    Core(android.content.Context app, Profile profile, JSONObject state, JSONObject sub, boolean tunnel, boolean probes) {}
    void validate() { if (reject) throw new IllegalArgumentException("校验拒绝"); }
}
public final class SubscriptionWorker {
    static volatile String header;
    static volatile byte[] body;
    static volatile int code=200;
    // The numeric documentation addresses never leave this isolated process.
    static class Wire extends URLStreamHandler {
        protected URLConnection openConnection(URL url) { throw new AssertionError(); }
        protected URLConnection openConnection(URL url,Proxy proxy) {
            return new HttpsURLConnection(url) {
                public boolean usingProxy(){return false;}
                public void connect() {}
                public void disconnect() {}
                public String getCipherSuite(){return "";}
                public java.security.cert.Certificate[] getLocalCertificates(){return null;}
                public java.security.cert.Certificate[] getServerCertificates(){return null;}
                public int getResponseCode(){return code;}
                public InputStream getInputStream(){return new ByteArrayInputStream(body);}
                public String getHeaderField(String name){return name.equalsIgnoreCase("Subscription-Userinfo")?header:null;}
            };
        }
    }
    static byte[] cfg(int port) {
        return bytes(obj("proxies",new JSONArray().put(obj("name","Same","type","http","server","127.0.0.1","port",port))));
    }
    static void refresh(App app, JSONObject item, int port, String usage, boolean success) throws Exception {
        header=usage; body=cfg(port);
        CompletableFuture<String> result=new CompletableFuture<>();
        app.subs.refresh(item,false,()->result.complete("ok"),result::complete);
        String status=result.get(5,TimeUnit.SECONDS);
        if (success!=status.equals("ok")) throw new AssertionError(status);
        drain(app);
    }
    static void drain(App app) throws Exception { app.worker.submit(()->{}).get(4,TimeUnit.SECONDS); }
    static JSONObject sub(App app,int i) throws Exception { return array(app.state,"subscriptions").getJSONObject(i); }
    static String blob(App app,int i) throws Exception {return sub(app,i).getString("blob");}
    static JSONArray versions(App app) { return array(app.state,"localVersions"); }
    static void verify(App app) throws Exception {
        JSONObject first=Subscriptions.source("url","https://192.0.2.1/sub","A");
        JSONObject second=Subscriptions.source("url","https://192.0.2.2/sub","B");
        refresh(app,first,8100,"upload=12;download=88;total=200;expire=",true);
        assert PlanUsage.summary(sub(app,0)).contains("剩余");
        refresh(app,sub(app,0),8100,"upload=12;download=88;total=100;expire=0",true);
        assert PlanUsage.warning(sub(app,0)) && versions(app).length()==0;
        String old=blob(app,0);
        String copy=app.state.toString();
        for(int i=0;i<3;i++) {
            Core.reject=i==0; code=i==1?503:200;
            refresh(app,sub(app,0),i==2?0:8111,"upload=0;download=0;total=10",false);
            assert copy.equals(app.state.toString()) && old.equals(blob(app,0));
        }
        code=200; Core.reject=false;
        refresh(app,sub(app,0),8101,null,true);
        assert PlanUsage.summary(sub(app,0)).isEmpty() && versions(app).length()==1;
        assert Arrays.equals(app.vault.get(old),Native.parse(cfg(8100),false));
        refresh(app,second,8102,null,true);
        System.out.println("PASS worker load, quota-only, validation/network/parse failures, backup, missing header");
        List<JSONObject> selected=Arrays.asList(sub(app,0),sub(app,1));
        LocalVersions.merge(app,selected,"Test");
        drain(app);
        assert sub(app,2).getInt("count")==2 && !sub(app,2).getBoolean("mergePinned");
        String merged=blob(app,2);
        LocalVersions.refresh(app,sub(app,2)); drain(app);
        assert merged.equals(blob(app,2)) && versions(app).length()==1;
        refresh(app,sub(app,0),8103,null,true);
        Core.reject=true;
        LocalVersions.refresh(app,sub(app,2)); drain(app);
        assert merged.equals(blob(app,2)) && versions(app).length()==2;
        Core.reject=false;
        LocalVersions.refresh(app,sub(app,2)); drain(app);
        assert !merged.equals(blob(app,2)) && versions(app).length()==3;
        assert versions(app).getJSONObject(0).getString("blob").equals(merged);
        app.subs.select(sub(app,2).getString("id"),null); drain(app);
        app.choose(app.profile,"RULE","Same (2)",false,null); drain(app);
        assert sub(app,2).getBoolean("mergePinned");
        refresh(app,sub(app,1),8104,null,true);
        merged=blob(app,2);
        LocalVersions.refresh(app,sub(app,2)); drain(app);
        assert blob(app,2).equals(merged);
        System.out.println("PASS worker linked merge, no changes, rejection, implicit refresh, explicit pin and collision");
        String endpoint=String.join("",Collections.nCopies(64,"e"));
        JSONObject service=obj("ai",obj("target","NODE:Same","endpointId",endpoint));
        JSONObject policy=obj("services",service,"rules",new JSONArray().put(obj("type","DOMAIN","value","example.test","target","REJECT","enabled",true)),"rulesEnabled",true);
        app.edit(true,null,"policy",policy);drain(app);
        assert app.state.has("policy");
        LocalVersions.backup(app,sub(app,2)); drain(app);
        JSONObject backup=versions(app).getJSONObject(0);
        assert backup.getBoolean("manual");
        app.edit(true,null,"policy",obj("services",obj("ai","DIRECT"),"rules",new JSONArray()));drain(app);
        app.restorePolicy(backup,true);drain(app);
        assert app.state.getJSONObject("policy").getJSONObject("services").getJSONObject("ai").getString("endpointId").equals(endpoint);
        assert app.state.getJSONObject("policy").getJSONArray("rules").length()==0;
        app.restorePolicy(backup,false);drain(app);
        assert app.state.getJSONObject("policy").getJSONArray("rules").length()==1;
        Core.reject=true;
        String state=app.state.toString();
        LocalVersions.restore(app,backup);drain(app);
        assert state.equals(app.state.toString());
        Core.reject=false;
        LocalVersions.restore(app,backup);drain(app);
        JSONObject restored=sub(app,3);
        assert restored.getString("node").equals("Same (2)") && !restored.has("mergedFrom");
        assert !merged.equals(blob(app,3)) && Arrays.equals(app.vault.get(merged),app.vault.get(blob(app,3)));
        app.subs.remove(sub(app,0).getString("id"));drain(app);
        assert blob(app,1).equals(merged);
        LocalVersions.refresh(app,sub(app,1));drain(app);
        assert blob(app,1).equals(merged);
        LocalVersions.delete(app,backup);drain(app);
        String saved=app.state.toString();
        LocalVersions.restore(app,backup); app.restorePolicy(backup,true);drain(app);
        assert saved.equals(app.state.toString());
        app.state=app.vault.loadCatalog();
        for(String key:Vault.references(app.state)) assert app.vault.get(key).length>0;
        System.out.println("PASS worker encrypted backup, service endpoint & rule restore, failed restore, independent copy, deletion, stale selections, catalog reload");
    }
    public static void main(String[] args) throws Exception {
        URL.setURLStreamHandlerFactory(scheme->"https".equals(scheme)?new Wire():null);
        Path root=Files.createTempDirectory("worker-");
        App app=new App();
        app.vault=new Vault(root.toFile());app.ready=true;
        try { verify(app); }
        finally {
            app.worker.shutdownNow();app.network.shutdownNow();app.probes.shutdownNow();
            app.vault.save("catalog",bytes(obj("subscriptions",new JSONArray())));
            app.vault.loadCatalog();
            Files.delete(root.resolve("catalog.bin"));Files.delete(root);
        }
    }
}
