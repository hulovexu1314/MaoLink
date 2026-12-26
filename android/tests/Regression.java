package io.maolink.app;

import java.io.*;
import java.nio.file.*;
import java.util.*;
import android.util.AtomicFile;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;
import static io.maolink.app.Util.*;

public final class Regression {
    private static final String ID = "0123456789abcdef0123456789abcdef";
    private static void invalid(JSONObject catalog) throws Exception {
        try { Vault.references(catalog); throw new AssertionError("invalid catalog accepted"); }
        catch (IOException expected) {}
    }
    private static void blocked(Vault vault,Path a,Path b) throws Exception {
        try { vault.loadCatalog(); throw new AssertionError("damaged index accepted"); }
        catch (IOException | JSONException expected) {}
        assert Files.isRegularFile(a) && Files.isRegularFile(b);
    }
    private static void storage() throws Exception {
        Path root = Files.createTempDirectory("maolink-storage-");
        Vault vault = new Vault(root.toFile());
        assert vault.loadCatalog().length()==0;
        Path a = Files.createFile(root.resolve(ID+".bin")), b = Files.createFile(root.resolve(id()+".bin"));
        blocked(vault,a,b);
        byte[] empty = bytes(obj("subscriptions",new JSONArray()));
        vault.save("catalog",empty);
        AtomicFile.unavailable=true;
        blocked(vault,a,b);
        AtomicFile.unavailable=false;
        vault.save("catalog",bytes("invalid json"));
        blocked(vault,a,b);
        JSONArray valid = new JSONArray().put(obj("id","a","kind","text","blob",ID));
        JSONArray malformed = new JSONArray(valid.toString()).put(obj("id","b","blob","invalid"));
        vault.save("catalog",bytes(obj("subscriptions",malformed)));
        blocked(vault,a,b);
        vault.save("catalog",bytes(obj("subscriptions",valid)));
        vault.loadCatalog();
        assert Files.isRegularFile(a) && !Files.exists(b);
        // A history record has exclusive ownership of its encrypted blob.
        // Removing a source must not prune a separately saved manual backup.
        String backup=id();
        byte[] sample=bytes(obj("name","version fixture"));
        vault.save(backup,sample);
        JSONObject archived=obj("subscriptions",new JSONArray());
        LocalVersions.push(archived,LocalVersions.version(archived,valid.getJSONObject(0),backup,true));
        vault.save("catalog",bytes(archived));
        JSONObject reopened=vault.loadCatalog();
        assert !Files.exists(a) && Arrays.equals(vault.get(backup),sample);
        assert Vault.references(reopened).equals(Collections.singleton(backup));
        LocalVersions.find(reopened,array(reopened,"localVersions").getJSONObject(0),true);
        vault.save("catalog",bytes(reopened));
        vault.loadCatalog();
        assert !Files.exists(root.resolve(backup+".bin"));
        vault.save("catalog",empty);
        vault.loadCatalog();
        assert !Files.exists(a);
        traffic(vault);
        health(vault);
        Files.delete(root.resolve("health.bin"));
        Files.delete(root.resolve("catalog.bin"));
        Files.delete(root.resolve("traffic.bin"));
        Files.delete(root);
    }
    private static void health(Vault vault) throws Exception {
        JSONObject q=obj("scope","wifi","now",2000000,"current","First","smart",true,"level",1,
                "endpoints",obj("First","server-a","Second","server-b"),"round",obj("First",70,"Second",45));
        for(int i=0;i<3;i++) {
            set(q,"now",2000000+60*i);
            JSONObject report=Native.health(vault.get("health"),q);
            assert report.getString("pick").equals("First");
            JSONObject stats=report.getJSONObject("nodes").getJSONObject("Second");
            assert stats.getInt("count")==i+1 && stats.getInt("median")==45;
            assert stats.getInt("score")== (i<2 ? -1 : 100);
            vault.save("health",bytes(report.getJSONObject("history")));
        }
        byte[] history=vault.get("health");
        assert !str(history).contains("server-a") && !str(history).contains("First");
        set(q,"level",2);
        assert Native.health(history,q).getString("pick").equals("Second");
        set(q,"round",obj("First",-1,"Second",45));
        assert Native.health(history,q).getBoolean("retry");
        set(q,"confirmed",true);
        assert Native.health(history,q).getString("pick").equals("Second");
        set(q,"round",obj("First",-1,"Second",-1),"now",2000200);
        JSONObject failed=Native.health(history,q);
        assert failed.getBoolean("outage") && failed.getString("pick").isEmpty();
        assert failed.getJSONObject("nodes").getJSONObject("First").getInt("count")==3;
        set(q,"scope","mobile","round",obj());
        assert Native.health(history,q).getJSONObject("nodes").length()==0;
        set(q,"scope","wifi","now",2000200+7*86400);
        assert Native.health(history,q).getJSONObject("history").getJSONObject("records").length()==0;
    }
    private static void catalog() throws Exception {
        Path temp = Files.createTempDirectory("maolink-catalog-");
        try {
            assert !Vault.hasProfileFiles(temp.toFile());
            for (String name : new String[]{ID+".bin",ID+".bin.bak","catalog.bin","catalog.bin.new"}) {
                Path file = Files.createFile(temp.resolve(name));
                assert Vault.hasProfileFiles(temp.toFile());
                Files.delete(file);
            }
        } finally { Files.delete(temp); }
        assert Vault.references(obj("subscriptions",new JSONArray())).isEmpty();
        JSONArray entries = new JSONArray().put(obj("id","a","kind","account"))
                .put(obj("id","b","kind","file","blob",ID));
        assert Vault.references(obj("subscriptions",entries,"active","b")).equals(Collections.singleton(ID));
        invalid(obj("subscriptions","not a list"));
        invalid(obj("subscriptions",new JSONArray().put(obj("id","a","kind","file"))));
        invalid(obj("subscriptions",entries,"active","missing"));
        invalid(obj("subscriptions",entries.put(obj("id","a","blob",ID))));
    }
    private static void library() throws Exception {
        JSONObject usage=PlanUsage.parse("Upload=5; download=85; total=100; expire=1800000000; other=private");
        assert usage.length()==4;
        JSONObject item=obj("kind","url","usage",usage);
        PlanUsage plan=new PlanUsage(item,1799999900000L);
        assert plan.used==90 && plan.expiry==1800000000000L && plan.warnings.size()==2;
        assert PlanUsage.summary(item).contains("剩余") && PlanUsage.warning(item);
        assert PlanUsage.summary(set(copy(item),"kind","account")).isEmpty();
        assert PlanUsage.parse("upload=-1").length()==0 && PlanUsage.parse("expire=1;expire=2").length()==0;
        assert PlanUsage.parse("total=9223372036854775808").length()==0 && PlanUsage.parse(null).length()==0;
        assert new PlanUsage(obj("kind","url","usage",PlanUsage.parse("upload=9223372036854775807;download=1")),0).used==-1;
        assert new PlanUsage(obj("kind","url","usage",PlanUsage.parse("total=100;download=1")),0).used==-1;
        set(item,"id","one","blob",ID,"name","test","origin","https://fixture.invalid/private","token","private",
                "node","HK","group","Main","exclude","JP","smart",true,"smartLevel",2);
        JSONObject state=obj("subscriptions",new JSONArray().put(item),
                "policy",obj("rules",new JSONArray().put(obj("target","REJECT")),"rulesEnabled",true,
                        "services",obj("ai","PROXY"),"landings",new JSONArray().put(obj("password","private"))));
        String backup=id();
        JSONObject snap=LocalVersions.version(state,item,backup,true);
        assert !snap.toString().contains("private") && !snap.has("usage") && snap.getBoolean("smart");
        assert snap.getString("exclude").equals("JP") && snap.getString("node").equals("HK");
        LocalVersions.push(state,snap);
        assert snap.getInt("smartLevel")==2;
        set(state.getJSONObject("policy"),"services",obj("video","REJECT"));
        assert LocalVersions.services(state,snap).getJSONObject("services").getString("ai").equals("PROXY");
        assert LocalVersions.rules(state,snap).getJSONObject("services").has("video");
        JSONObject expired=copy(state);
        LocalVersions.find(expired,snap,true);
        try { LocalVersions.services(expired,snap); throw new AssertionError("expired version"); }
        catch (IllegalArgumentException expected) { assert expected.getMessage().contains("已变更"); }
        assert LocalVersions.snapshot(state,"Test").getString("name").equals("Test (2)");
        JSONObject next=copy(state);
        JSONArray sources=next.getJSONArray("subscriptions");
        sources.put(obj("id","two","kind","file","blob",id(),"name","another source"));
        JSONObject merged=set(LocalVersions.snapshot(next,"Merged"),"id","three","blob",id(),
                "mergedFrom",new JSONArray().put("one").put("two"));
        sources.put(merged);
        assert LocalVersions.linked(next,merged).get(1).getString("id").equals("two");
        for (String key:new String[]{"one","three","missing"}) {
            try {
                LocalVersions.linked(next,set(copy(merged),"mergedFrom",new JSONArray().put("one").put(key)));
                throw new AssertionError("duplicate, self or missing source accepted");
            } catch (IllegalArgumentException expected) {}
        }
        set(sources.getJSONObject(1),"kind","account");
        try { LocalVersions.linked(next,merged); throw new AssertionError("login linked to snapshot"); }
        catch (IllegalArgumentException expected) {}
        for (int i=0;i<5;i++) LocalVersions.push(state,LocalVersions.version(state,item,id(),false));
        assert array(state,"localVersions").length()==4 && Vault.references(state).size()==5;
        assert LocalVersions.rules(state,snap).getJSONArray("rules").length()==1;
        for (int i=0;i<15;i++) LocalVersions.push(state,LocalVersions.version(state,set(copy(item),"id",id()),id(),false));
        assert array(state,"localVersions").length()==LocalVersions.AUTO+1 && Vault.references(state).contains(backup);
        invalid(set(copy(state),"localVersions",new JSONArray().put(obj("blob",ID))));
        invalid(set(copy(state),"localVersions","invalid"));
        invalid(set(copy(state),"localVersions",new JSONArray().put(obj("blob","catalog"))));
    }
    private static JSONObject group(String name,String type,String... members) {
        return obj("name",name,"type",type,"proxies",new JSONArray(Arrays.asList(members)));
    }
    private static void choices() throws Exception {
        JSONArray leaves = new JSONArray();
        for (String name : new String[]{"HK","JP","US","自动候选 · Manual"})
            leaves.put(obj("name",name,"type","http"));
        JSONArray groups = new JSONArray().put(group("Main","select","DIRECT","JP"))
                .put(group("Empty","select","DIRECT","PASS"))
                .put(group("Manual","select","HK","JP"))
                .put(group("Auto","url-test","Manual","US","HK"));
        byte[] config = bytes(obj("proxies",leaves,"proxy-groups",groups));
        Profile p = new Profile(ID,config,obj());
        JSONObject entry = obj("group","Main");
        assert p.selected(entry,true).equals("JP");
        assert p.first("Main",true).equals("JP") && p.first("Empty",true).isEmpty();
        set(entry,"node","DIRECT");
        assert p.selected(entry,true).equals("JP") && p.selected(entry,false).equals("DIRECT");
        set(entry,"group","Auto","node","Manual","exclude","HK");
        p = new Profile(ID,config,entry);
        p.normalizeSelection(entry);
        assert p.selected(entry,true).equals("Manual");
        assert p.groups.get("Auto").equals(Arrays.asList("Manual","US"));
        assert p.runtimeChoice("Auto","Manual").equals("自动候选 · Manual-2");
        assert p.runtimeChoice("Manual","HK").equals("HK") && p.groups.get("Manual").contains("HK");
        set(entry,"exclude","HK,JP");
        p = new Profile(ID,config,entry);
        p.normalizeSelection(entry);
        assert p.groups.get("Auto").equals(Collections.singletonList("US"));
        assert entry.getString("node").isEmpty() && p.selected(entry,true).isEmpty();
        set(entry,"exclude","HK,JP,US");
        try { new Profile(ID,config,entry); throw new AssertionError("empty automatic group accepted"); }
        catch (IllegalArgumentException expected) {}
        set(entry,"exclude","");
        p = new Profile(ID,config,entry);
        assert p.groups.get("Auto").equals(Arrays.asList("Manual","US","HK"));
        assert p.runtimeChoice("Auto","Manual").equals("Manual");
    }
    private static void strictGraph() throws Exception {
        JSONArray leaves=new JSONArray().put(obj("name","JP","type","http")).put(obj("name","HK","type","http"));
        JSONArray groups=new JSONArray().put(group("Main","select","DIRECT","Dead","JP"))
                .put(group("Dead","select","DIRECT","PASS"))
                .put(group("Blocked","select","Dead","REJECT","REJECT-DROP"))
                .put(group("Nested","select","Blocked","Dead","Hidden"))
                .put(group("Hidden","fallback","Blocked","JP"))
                .put(group("Auto","url-test","Blocked","Dead","Nested","HK"))
                .put(group("Top","select","Dead","Auto","JP"));
        byte[] config=bytes(obj("proxies",leaves,"proxy-groups",groups));
        JSONObject item=obj("group","Main","node","Dead");
        Profile p=new Profile(ID,config,item);
        assert p.first("Main",true).equals("JP") && p.selected(item,true).equals("JP");
        assert p.first("Main",false).equals("DIRECT") && p.selected(item,false).equals("Dead");
        assert p.first("Dead",true).isEmpty() && p.first("Blocked",true).isEmpty();
        assert p.first("Nested",true).equals("Hidden") && p.first("Auto",true).equals("Nested");
        assert p.first("Top",true).equals("Auto") && !p.allowed("Auto","Blocked",true);
        set(item,"group","Blocked","node","");
        assert !p.strictSelectionAvailable(item);
        for(String reject : new String[]{"REJECT","REJECT-DROP"}) {
            set(item,"node",reject);
            assert p.strictSelectionAvailable(item) && p.selected(item,true).equals(reject);
        }
        set(item,"group","Auto","node","Dead","exclude","HK");
        p=new Profile(ID,config,item);
        assert p.first("Auto",true).equals("Nested") && p.selected(item,true).isEmpty();
        assert p.selected(item,false).equals("Dead");
    }
    private static void selectionStatus() {
        JSONObject active=obj("now","Probe","fixed","");
        assert Core.selection(active,true).isEmpty() && Core.selection(active,false).equals("Probe");
        set(active,"fixed","Pinned");
        assert Core.selection(active,true).equals("Pinned");
        try { Core.selection(obj("now","Probe"),true); throw new AssertionError("missing pin state"); }
        catch (IllegalArgumentException expected) {}
        try { Core.selection(obj("now",""),false); throw new AssertionError("missing selector state"); }
        catch (IllegalArgumentException expected) {}
    }
    private static JSONObject snapshot(long mib) {
        long down = mib << 20;
        JSONObject row = obj("id","flow","download",down,"metadata",obj("host","a.test"));
        return obj("downloadTotal",down,"connections",new JSONArray().put(row));
    }
    private static JSONObject shifted(long mib,int index) throws Exception {
        JSONObject data=snapshot(mib);
        JSONArray rows=array(data,"connections");
        JSONObject row=rows.getJSONObject(0);
        for(int i=0;i<index;i++) rows.put(i,obj("id","other-"+i));
        rows.put(index,row);
        return data;
    }
    private static void sampleBoundary() throws Exception {
        for(int index : new int[]{4095,4096,6010}) {
            Traffic traffic=new Traffic();
            traffic.reset();
            traffic.update(snapshot(10),true,true);
            traffic.update(shifted(100,index),false,true);
            traffic.update(snapshot(101),true,true);
            JSONObject summary=traffic.summary(1,"all");
            assert summary.optLong("download")==11L<<20;
            assert object(summary,"names").optLong("a.test")==11L<<20;
            traffic.update(shifted(120,index),true,true);
            traffic.update(snapshot(121),true,true);
            assert object(traffic.summary(1,"all"),"names").optLong("a.test")==((index<4096?31L:12L)<<20);
            traffic.update(shifted(199,index),true,false);
            traffic.update(snapshot(200),true,true);
            assert object(traffic.summary(1,"all"),"names").optLong("a.test")==((index<4096?32L:13L)<<20);
            traffic.end();
            traffic.reset();
            traffic.update(snapshot(3),true,true);
            assert object(traffic.summary(1,"all"),"names").optLong("a.test")==((index<4096?35L:16L)<<20);
        }
    }
    private static void traffic(Vault vault) throws Exception {
        Traffic traffic = new Traffic();
        traffic.reset();
        traffic.update(snapshot(10),true,true);
        traffic.update(snapshot(100),false,true);
        traffic.update(snapshot(101),true,true);
        JSONObject summary = traffic.summary(1,"all");
        assert summary.optLong("download")==11L<<20;
        assert object(summary,"names").optLong("a.test")==11L<<20;
        traffic.update(snapshot(150),true,false);
        traffic.update(snapshot(152),true,true);
        assert object(traffic.summary(1,"all"),"names").optLong("a.test")==13L<<20;
        traffic.clear(vault,false);
        traffic.update(snapshot(180),false,true);
        traffic.update(snapshot(181),true,true);
        assert object(traffic.summary(1,"all"),"names").optLong("a.test")==1L<<20;
    }
    private static void appRouting() {
        String self="io.maolink.app";
        assert ConnectionPolicy.applications(obj(),self,28,true,true).isEmpty();
        for (String mode:new String[]{"include","exclude"}) {
            JSONObject options=obj("allowDirectFallback",true,"applicationMode",mode,
                    "applicationPackages",new JSONArray().put("org.example.app").put("org.example.app"));
            assert ConnectionPolicy.applications(options,self,29,true,false).equals(Collections.singleton("org.example.app"));
            for (int scenario=0;scenario<8;scenario++) {
                JSONObject invalid=copy(options);
                if (scenario==0) set(invalid,"allowDirectFallback",false);
                if (scenario==1) set(invalid,"applicationPackages",new JSONArray());
                if (scenario==2) set(invalid,"applicationPackages",new JSONArray().put(self));
                if (scenario==3) set(invalid,"applicationPackages",new JSONArray().put("invalid name"));
                if (scenario==4) set(invalid,"applicationMode","bad");
                try {
                    ConnectionPolicy.applications(invalid,self,scenario==5?28:29,scenario!=6,scenario==7);
                    throw new AssertionError("invalid application policy accepted: "+scenario);
                } catch (IllegalArgumentException expected) {}
            }
        }
        assert ServiceRouting.describe(null,"GROUP:unknown").contains("拒绝");
        assert ServiceRouting.describe(null,"NODE:unknown").contains("拒绝");
        assert ServiceRouting.describe(null,"").equals("跟随订阅");
    }
    public static void main(String[] args) throws Exception {
        if (!Regression.class.desiredAssertionStatus()) throw new IllegalStateException("Use java -ea");
        HealthExtra.run();
        RoutingExtra.run();
        SubscriptionExtra.run();
        for (int id=0;id<6;id++) {
            String service=new String[]{"ChatGPT","Claude","Gemini","YouTube","Netflix","Disney+"}[id];
            assert Native.probeVerdict(id,200,bytes("<html><title>"+service+"</title>"),"").equals("入口可访问");
            assert Native.probeVerdict(id,200,bytes("<title>Login | "+service+"</title>"),"").equals("需要登录");
            assert Native.probeVerdict(id,200,bytes("<title>Maintenance | "+service+"</title>"),"").equals("无法判断");
            assert Native.probeVerdict(id,403,bytes("unsupported_country_region_territory"),"").equals("地区或政策限制");
            assert Native.probeVerdict(id,302,new byte[0],"/sign-in").equals("需要登录");
            assert Native.probeVerdict(id,302,new byte[0],"/#/login").equals("重定向，待确认");
            assert Native.probeVerdict(id,429,new byte[0],"").equals("请求频率受限");
        }
        assert Native.probeVerdict(6,204,new byte[0],"").equals("连通");
        assert Native.probeVerdict(7,200,new byte[0],"").equals("响应异常");
        System.out.println("PASS JNI service verdicts for six services and two connectivity references");
        byte[] body=new byte[65536];
        java.util.concurrent.atomic.AtomicBoolean stop=new java.util.concurrent.atomic.AtomicBoolean();
        assert Checkup.prefix(new java.io.ByteArrayInputStream(body),stop,android.os.SystemClock.elapsedRealtime()).length==32768;
        stop.set(true);
        assert Checkup.prefix(new java.io.ByteArrayInputStream(body),stop,android.os.SystemClock.elapsedRealtime()).length==0;
        assert Checkup.advice(0,0).contains("没有");
        assert Checkup.advice(1,2).contains("部分");
        assert Checkup.advice(2,2).contains("连通");
        assert Checkup.advice(0,2).contains("重测");
        System.out.println("PASS Android diagnostics, capped response and cancellation");
        catalog();
        library();
        System.out.println("PASS Android subscription counters, source references, version retention and backup fields");
        appRouting();
        choices();
        strictGraph();
        selectionStatus();
        sampleBoundary();
        storage();
        System.out.println("PASS Android catalog, strict selection, automatic group projection and traffic accounting");
    }
}
