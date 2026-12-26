package io.maolink.app;

import com.sun.net.httpserver.HttpsConfigurator;
import com.sun.net.httpserver.HttpsServer;
import java.io.*;
import java.net.*;
import java.nio.file.*;
import java.security.KeyStore;
import java.util.*;
import javax.net.ssl.*;
import org.json.JSONObject;
import static io.maolink.app.Util.*;

// A loopback fixture for the response reader. URL validation remains in the
// production request path. Trust this one ephemeral certificate only in the test client.
public final class HttpsRegression {
    static SSLContext createContext() throws Exception {
        Path root=Files.createTempDirectory("maolink-https-");
        Path file=root.resolve("fixture.p12");
        String password=UUID.randomUUID().toString();
        try {
            ProcessBuilder tool=new ProcessBuilder(Paths.get(System.getProperty("java.home"),"bin","keytool.exe").toString(),
                    "-J-Duser.language=en","-genkeypair","-keyalg","EC","-groupname","secp256r1","-alias","test","-dname","CN=localhost",
                    "-ext","SAN=ip:127.0.0.1","-validity","1","-storetype","PKCS12","-keystore",file.toString(),
                    "-storepass:env","MAOLINK_HTTPS_FIXTURE");
            tool.environment().put("MAOLINK_HTTPS_FIXTURE",password);
            if (tool.inheritIO().start().waitFor()!=0) throw new IOException("Could not create HTTPS fixture");
            KeyStore keys=KeyStore.getInstance("PKCS12");
            try (InputStream in=Files.newInputStream(file)) { keys.load(in,password.toCharArray()); }
            KeyManagerFactory km=KeyManagerFactory.getInstance(KeyManagerFactory.getDefaultAlgorithm());
            TrustManagerFactory tm=TrustManagerFactory.getInstance(TrustManagerFactory.getDefaultAlgorithm());
            km.init(keys,password.toCharArray());
            tm.init(keys);
            SSLContext tls=SSLContext.getInstance("TLS");
            tls.init(km.getKeyManagers(),tm.getTrustManagers(),null);
            return tls;
        } finally {
            Files.deleteIfExists(file);
            Files.deleteIfExists(root);
        }
    }
    private static byte[] execute(String base,String path,SSLContext tls,int limit,JSONObject sub) throws Exception {
        HttpsURLConnection c=(HttpsURLConnection)new URL(base+path).openConnection(Proxy.NO_PROXY);
        c.setSSLSocketFactory(tls.getSocketFactory());
        c.setConnectTimeout(3000); c.setReadTimeout(3000);
        c.setInstanceFollowRedirects(false);
        try { return Util.readResponse(c,limit,sub); }
        finally { c.disconnect(); }
    }
    public static void main(String[] args) throws Exception {
        if (!HttpsRegression.class.desiredAssertionStatus()) throw new AssertionError("Use -ea");
        SSLContext tls=createContext();
        HttpsServer server=HttpsServer.create(new InetSocketAddress("127.0.0.1",0),0);
        server.setHttpsConfigurator(new HttpsConfigurator(tls));
        byte[] data=bytes("proxies: [{name: Local, type: http, server: 127.0.0.1, port: 8080}]");
        long expires=System.currentTimeMillis()/1000+86400;
        server.createContext("/", exchange->{
            String path=exchange.getRequestURI().getPath();
            int status=path.equals("/move")?302:path.equals("/error")?503:200;
            if (status==302) exchange.getResponseHeaders().set("Location","/ok");
            if (!path.equals("/missing")) exchange.getResponseHeaders().set("sUbScRiPtIoN-uSeRiNfO",
                    "upload=10; Download=80; total=100; expire="+expires);
            exchange.sendResponseHeaders(status,data.length);
            try (OutputStream out=exchange.getResponseBody()) { out.write(data); }
            finally { exchange.close(); }
        });
        server.start();
        try {
            String base="https://127.0.0.1:"+server.getAddress().getPort();
            JSONObject item=obj("kind","url");
            assert Arrays.equals(data,execute(base,"/ok",tls,data.length,item));
            PlanUsage usage=new PlanUsage(item,System.currentTimeMillis());
            assert usage.used==90 && usage.total==100 && usage.expiry==expires*1000;
            assert usage.warnings.contains("即将到期") && usage.warnings.contains("流量不足");
            execute(base,"/missing",tls,LIMIT,item);
            assert item.getJSONObject("usage").length()==0;
            for (String path:new String[]{"/move","/error","/too-large"}) {
                try { execute(base,path,tls,path.equals("/too-large")?5:LIMIT,item); throw new AssertionError(path); }
                catch (IllegalArgumentException expected) {
                    assert item.getJSONObject("usage").length()==0;
                }
            }
            System.out.println("PASS HTTPS loopback: mixed-case usage header, quota/expiry, missing header, redirect, HTTP 503, body limit");
        } finally { server.stop(0); }
    }
}
