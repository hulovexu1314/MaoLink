package io.maolink.app;

import java.nio.file.Files;
import java.nio.file.Path;
import java.util.*;
import org.json.JSONArray;
import org.json.JSONObject;
import static io.maolink.app.Util.*;

// Run by the desktop JVM with the same encrypted Vault used by Regression.
final class SubscriptionExtra {
    private static PlanUsage usage(String header,long now) {
        return new PlanUsage(obj("kind","url","usage",PlanUsage.parse(header)),now);
    }
    private static void headers() {
        long now=1800000000000L;
        PlanUsage forever=usage("upload=1073741824; Download = 9663676416; total=107374182400; expire= ;",now);
        assert forever.used==10737418240L && forever.total==107374182400L;
        assert forever.expiry==0 && forever.warnings.isEmpty() && forever.summary().contains("剩余");
        PlanUsage due=usage("download=09; upload=0; total=10; expire=1800604800000",now);
        assert due.expiry==now+7*86400000L && due.warnings.equals(Arrays.asList("即将到期","流量不足"));
        PlanUsage full=usage("upload=1;download=11;total=10;expire=1800000000;",now);
        assert full.warnings.equals(Arrays.asList("已到期","已用尽"));
        assert usage("upload=0;download=0;total=0;expire=0",now).warnings.isEmpty();
        PlanUsage partial=usage("upload=1; upload=4; UPLOAD=8; download=10; total=10; expire=1800000000",now);
        assert partial.used==-1 && partial.warnings.equals(Collections.singletonList("已到期"));
        assert usage("upload=3;download=7;total=11;expire=null",now).warnings.size()==1;
        assert PlanUsage.parse("total=10;"+String.join("",Collections.nCopies(2048,"x"))).length()==0;
    }
    private static byte[] profile(String name,int port) {
        JSONObject node=obj("name",name,"type","http","server","127.0.0.1","port",port);
        JSONObject group=obj("name","G","type","select","proxies",new JSONArray().put(name));
        return bytes(obj("proxies",new JSONArray().put(node),"proxy-groups",new JSONArray().put(group)));
    }
    private static void merges() throws Exception {
        byte[] before=profile("Same",8100), after=profile("Same",8101), renamed=profile("New",8100);
        JSONObject target=obj("node","Same","mergePinned",false);
        LocalVersions.checkSelection(target,before,after);
        LocalVersions.checkSelection(target,before,renamed);
        set(target,"mergePinned",true);
        for (int legacy=0;legacy<=1;legacy++) {
            if (legacy==1) target.remove("mergePinned");
            LocalVersions.checkSelection(target,before,before);
            for (byte[] changed:new byte[][]{after,renamed}) {
                try { LocalVersions.checkSelection(target,before,changed); throw new AssertionError("manual node silently changed"); }
                catch (IllegalArgumentException expected) { }
            }
        }
        LocalVersions.checkSelection(set(target,"smart",true),before,after);
    }
    private static void history() throws Exception {
        Path root=Files.createTempDirectory("maolink-version-");
        Vault vault=new Vault(root.toFile());
        JSONObject old=obj("id","old-install","kind","url","name","Fixture","blob",id(),"count",1,
                "origin","https://example.invalid/not-copied","node","Same","group","G","exclude","JP");
        JSONObject state=obj("subscriptions",new JSONArray().put(old),"active","old-install");
        byte[] config=profile("Same",8100);
        vault.save(old.getString("blob"),config);
        vault.save("catalog",bytes(state));
        state=vault.loadCatalog(); // catalog predating usage, links and history
        assert !state.has("localVersions") && PlanUsage.summary(old).isEmpty();
        String endpoint=String.join("",Collections.nCopies(64,"e"));
        JSONObject service=obj("ai",obj("target","NODE:Same","endpointId",endpoint));
        JSONObject policy=obj("services",service,"rules",new JSONArray().put(obj("target","REJECT")),
                "rulesEnabled",true,"landings",new JSONArray().put(obj("password","not-copied")));
        set(state,"policy",policy);
        String first=id();
        JSONObject record=LocalVersions.version(state,old,first,true);
        assert !record.toString().contains("not-copied") && record.optString("exclude").equals("JP");
        LocalVersions.push(state,record);
        vault.save(first,config);
        for (int i=1;i<LocalVersions.MANUAL;i++) {
            String blob=id();
            LocalVersions.push(state,LocalVersions.version(state,old,blob,true));
            vault.save(blob,config);
        }
        String prior=state.toString();
        try { LocalVersions.push(state,LocalVersions.version(state,old,id(),true)); throw new AssertionError("manual limit"); }
        catch (IllegalArgumentException expected) { assert prior.equals(state.toString()); }
        ArrayList<String> revisions=new ArrayList<>();
        for (int k=0;k<5;k++) {
            String blob=id();
            revisions.add(blob);
            vault.save(blob,profile("Same",8200+k));
            List<String> removed=LocalVersions.push(state,LocalVersions.version(state,old,blob,false));
            if (k<3) assert removed.isEmpty();
            else assert removed.equals(Collections.singletonList(revisions.get(k-3)));
            vault.save("catalog",bytes(state));
            state=vault.loadCatalog();
            for (String expired:removed) assert !Files.exists(root.resolve(expired+".bin"));
        }
        assert Vault.references(state).size()==LocalVersions.MANUAL+3+1;
        assert Arrays.equals(config,vault.get(first));
        JSONObject latest=array(state,"localVersions").getJSONObject(0);
        Profile restored=new Profile(latest.getString("blob"),vault.get(latest.getString("blob")),latest);
        assert restored.selected(latest,false).equals("Same") && restored.endpoints.getJSONArray("Same").getInt(2)==8204;
        JSONObject current=obj("services",obj("ai","DIRECT"),"rules",new JSONArray(),"landings",new JSONArray().put("keep"));
        set(state,"policy",current);
        JSONObject restoredServices=LocalVersions.services(state,record), restoredRules=LocalVersions.rules(state,record);
        assert restoredServices.getJSONObject("services").getJSONObject("ai").getString("endpointId").equals(endpoint);
        assert restoredServices.getJSONArray("rules").length()==0 && restoredServices.getJSONArray("landings").getString(0).equals("keep");
        assert restoredRules.getJSONObject("services").getString("ai").equals("DIRECT") && restoredRules.getBoolean("rulesEnabled");
        LocalVersions.find(state,record,false).remove("services");
        try { LocalVersions.services(state,record); throw new AssertionError("old record cleared services"); }
        catch (IllegalArgumentException expected) { }
        LocalVersions.find(state,record,true);
        try { LocalVersions.rules(state,record); throw new AssertionError("deleted record restored stale rules"); }
        catch (IllegalArgumentException expected) { }
        assert object(current,"services").getString("ai").equals("DIRECT");
        vault.save("catalog",bytes(obj("subscriptions",new JSONArray())));
        vault.loadCatalog();
        Files.delete(root.resolve("catalog.bin"));
        Files.delete(root);
    }
    static void run() throws Exception {
        headers();
        merges();
        history();
        System.out.println("PASS Android real-size subscription counters, merge pins, legacy catalog, encrypted eviction and separate restore");
    }
}
