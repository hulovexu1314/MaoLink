package io.maolink.app;

import static io.maolink.app.Util.*;
import java.io.IOException;
import java.util.*;
import org.json.JSONArray;
import org.json.JSONObject;

// These three host-only doubles replace the engine, VPN and catalog while
// App.mode, its worker queue and rollback handling run from the app classes.
final class Core {
    int requests, failOn;
    boolean closed;
    String via = "";
    final Map<String,String> selectors = new HashMap<>();
    final ArrayList<String> writes = new ArrayList<>();
    int failWrite, ignoreWrite, failRead, reads;
    String selection(String group,boolean automatic) throws IOException {
        if (closed) throw new AssertionError("read after close");
        if (automatic!=group.equals("Auto")) throw new AssertionError("incorrect fixed/now read");
        if (++reads==failRead || !selectors.containsKey(group)) throw new IOException("read failed");
        return selectors.get(group);
    }
    void choose(String group,String choice) throws IOException {
        if (closed) throw new AssertionError("write after close");
        writes.add(group+"="+choice);
        if (writes.size()!=ignoreWrite) selectors.put(group,choice);
        if (writes.size()==failWrite) throw new IOException("lost acknowledgement");
    }
    String mode = "global";
    void mode(String value) {
        if (closed) throw new AssertionError("command after close");
        mode = value;
        if (++requests==failOn) throw new IllegalArgumentException("acknowledgement timeout");
    }
    void close() { closed=true; }
}
final class MaoVpn {
    static void stop(App app) { app.status=App.STOPPING; }
}
final class Vault {
    boolean failed;
    byte[] catalog;
    void save(String name,byte[] data) throws Exception {
        if (failed) throw new java.io.IOException();
        catalog=data;
    }
}
public final class ModeRegression {
    private static void drain(App app) throws Exception { app.worker.submit(()->{}).get(); }
    private static JSONObject group(String name,String type,String... members) {
        return obj("name",name,"type",type,"proxies",new JSONArray(Arrays.asList(members)));
    }
    private static Core setup(App app,String via) throws Exception {
        Core engine=app.core=new Core();
        app.vault=new Vault();
        app.status=App.ON;
        engine.via=via;
        engine.selectors.put(via.isEmpty()?"GLOBAL":via,"Main");
        engine.selectors.put("Main","M");
        engine.selectors.put("M","JP");
        engine.selectors.put("Auto","");
        JSONObject sub=obj("id","s","group","Main","node","M","exclude","HK");
        app.state=obj("active","s","subscriptions",new JSONArray().put(sub));
        JSONArray groups=new JSONArray().put(group("Main","select","M","HK"))
                .put(group("M","select","HK","JP"))
                .put(group("Auto","url-test","M","JP"))
                .put(group("Top","select","DIRECT","Dead","JP","REJECT"))
                .put(group("Dead","select","DIRECT","PASS"));
        JSONArray leaves=new JSONArray().put(obj("name","HK","type","http")).put(obj("name","JP","type","http"));
        app.profile=new Profile("test",bytes(obj("proxies",leaves,"proxy-groups",groups)),sub);
        return engine;
    }
    private static void choose(App app,String group,String name) throws Exception {
        app.choose(app.profile,group,name,false,null);
        drain(app);
    }
    private static void groupChanges(App app) throws Exception {
        for(String via : new String[]{"","Landing"}) {
            String root=via.isEmpty()?"GLOBAL":via;
            Core c=setup(app,via);
            Map<String,String> original=new HashMap<>(c.selectors);
            app.vault.failed=true;
            choose(app,"M","HK");
            assert c.writes.equals(Arrays.asList("M=HK",root+"=M",root+"=Main","M=JP"));
            assert original.equals(c.selectors) && app.status==App.ON && !c.closed;
            assert Profile.active(app.state).getString("group").equals("Main");

            c=setup(app,via);
            c.failRead=2;
            choose(app,"M","HK");
            assert c.writes.isEmpty() && original.equals(c.selectors);
            c=setup(app,via);
            c.failWrite=2;
            choose(app,"M","HK");
            assert c.writes.size()==2 && app.status==App.STOPPING && c.closed && app.vault.catalog==null;
            // Simulate a request that timed out before taking effect. Even a
            // successful rollback read at this point could not fence it out.
            c=setup(app,via);
            c.failWrite=c.ignoreWrite=1;
            choose(app,"M","HK");
            assert c.closed && c.writes.size()==1 && original.equals(c.selectors);
            choose(app,"M","JP");
            assert c.writes.size()==1 && app.vault.catalog==null;
            c=setup(app,via);
            c.failRead=4;
            choose(app,"M","HK");
            assert c.writes.size()==4 && original.equals(c.selectors) && !c.closed && app.vault.catalog==null;
            c=setup(app,via);
            c.ignoreWrite=1;
            choose(app,"M","HK");
            assert original.equals(c.selectors) && app.vault.catalog==null;

            c=setup(app,via);
            app.vault.failed=true;
            c.ignoreWrite=4;
            choose(app,"M","HK");
            assert app.status==App.STOPPING && c.closed && c.writes.size()==4;

            c=setup(app,via);
            app.vault.failed=true;
            c.failWrite=3;
            choose(app,"M","HK");
            assert app.status==App.STOPPING && c.closed && c.writes.size()==4;
            assert c.selectors.get("M").equals("JP");

            c=setup(app,via);
            choose(app,"M","HK");
            assert c.selectors.get(root).equals("M") && c.selectors.get("M").equals("HK");
            assert Profile.active(json(app.vault.catalog)).getString("group").equals("M");
            c.writes.clear();
            app.vault.failed=true;
            choose(app,"M","JP");
            assert c.writes.equals(Arrays.asList("M=JP","M=HK")) && !c.closed;
        }
        Core c=setup(app,"");
        String mapped=app.profile.runtimeChoice("Auto","M");
        assert !mapped.equals("M");
        app.vault.failed=true;
        choose(app,"Auto","M");
        assert c.writes.equals(Arrays.asList("Auto="+mapped,"GLOBAL=Auto","GLOBAL=Main","Auto="));
        assert c.selectors.get("Auto").isEmpty() && !c.closed;
        app.vault.failed=false;
        choose(app,"Auto","M");
        assert c.selectors.get("Auto").equals(mapped);
        assert Profile.active(json(app.vault.catalog)).getString("node").equals("M");
        app.vault.failed=true;
        choose(app,"Auto","");
        assert c.selectors.get("Auto").equals(mapped) && !c.closed;
        app.vault.failed=false;
        choose(app,"Auto","");
        assert c.selectors.get("Auto").isEmpty() && Profile.active(json(app.vault.catalog)).getString("node").isEmpty();
        c=setup(app,"");
        c.selectors.put("Top","JP");
        choose(app,"Top","Dead");
        assert c.writes.isEmpty() && app.vault.catalog==null;
        choose(app,"Top",app.profile.first("Top",true));
        assert c.selectors.get("GLOBAL").equals("Top") && c.selectors.get("Top").equals("JP");
        choose(app,"Top","REJECT");
        assert c.selectors.get("Top").equals("REJECT") && Profile.active(json(app.vault.catalog)).getString("node").equals("REJECT");
        app.core=null;
        app.status=App.OFF;
        choose(app,"M","HK");
        assert Profile.active(json(app.vault.catalog)).getString("node").equals("HK");
        System.out.println("PASS App.choose nested groups, landing, pin/reset, save failure, reverse rollback and disconnect");
    }
    public static void main(String[] args) throws Exception {
        if (!ModeRegression.class.desiredAssertionStatus()) throw new IllegalStateException("Use java -ea");
        App app=new App();
        try {
            app.ready=true;
            app.status=App.ON;
            app.vault = new Vault();
            Core engine=app.core=new Core();
            app.state=obj("mode","global","allowDirectFallback",false);
            app.mode("direct");
            drain(app);
            assert engine.requests==0 && !engine.closed && app.status==App.ON;

            set(app.state,"allowDirectFallback",true);
            app.mode("rule");
            app.mode("global");
            drain(app);
            assert engine.requests==2 && !engine.closed && engine.mode.equals("global");

            // First command takes effect but times out. A queued command must
            // never use that channel or accept its delayed acknowledgement.
            engine.failOn=3;
            app.mode("direct");
            app.mode("rule");
            drain(app);
            assert engine.mode.equals("direct") && app.state.optString("mode").equals("global");
            assert engine.closed && engine.requests==3 && app.status==App.STOPPING;

            Core replacement=app.core=new Core();
            app.status=App.ON;
            app.vault.failed=true;
            app.mode("rule");
            drain(app);
            assert app.status==App.ON && replacement.requests==2 && replacement.mode.equals("global");
            replacement.failOn=4;
            app.mode("direct");
            drain(app);
            assert app.status==App.STOPPING && replacement.closed;
            System.out.println("PASS App.mode strict gate, consecutive switches, ACK timeout, rollback and rollback failure");
            groupChanges(app);
        } finally {
            app.worker.shutdownNow();
            app.network.shutdownNow();
            app.probes.shutdownNow();
        }
    }
}
