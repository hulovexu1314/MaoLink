package io.maolink.app;

import org.json.JSONArray;
import org.json.JSONObject;
import static io.maolink.app.Util.*;

// Host JVM, real JNI scorer, synthetic time and synthetic links only.
final class HealthExtra {
    private static final long START=2_200_000_000L; // Exercise the unsigned timestamp after 2038.
    private static final int DAY=86400, WEEK=7*DAY;
    private static final byte[] EMPTY=bytes("{}");
    private static JSONArray scope(String source,String network,boolean unified) {
        return new JSONArray().put(source).put(network).put(unified);
    }
    private static JSONObject query() {
        return obj("scope",scope("library-1","wifi",true),"now",START,"current","A","smart",true,
                "endpoints",obj("A","server-a","B","server-b","C","server-c"),"round",obj("A",80,"B",80));
    }
    private static JSONObject node(JSONObject report,String name) throws Exception {
        return report.getJSONObject("nodes").getJSONObject(name);
    }
    private static byte[] save(JSONObject report) throws Exception { return bytes(report.getJSONObject("history")); }
    private static void week() throws Exception {
        byte[] history=EMPTY;
        JSONObject q=query(), report=null;
        // Seven complete days at the real five-minute cadence. Round-trip the
        // persisted bytes at every step, including timeouts and spikes.
        for (int t=0;t<WEEK;t+=300) {
            int i=t/300;
            set(q,"now",START+t,"round",obj("A",60+t/DAY,"B",i%4==0?-1:i%4==1?500:40,"C",0));
            report=Native.health(history,q);
            history=save(report);
        }
        JSONObject a=node(report,"A"), b=node(report,"B"), c=node(report,"C");
        assert a.getInt("count")==2016 && a.getInt("median")==63 && a.getInt("uptime")==100;
        assert a.getJSONArray("trend").toString().equals("[60,61,62,63,64,65,66]");
        assert a.getLong("last")==START+WEEK-300 && report.getString("pick").equals("A");
        assert b.getInt("uptime")==75 && b.getInt("spread")==460 && b.getInt("spikes")==33;
        assert c.getInt("score")==0 && c.getJSONArray("trend").toString().equals("[0,0,0,0,0,0,0]");
        assert !str(history).contains("library-1") && !str(history).contains("server-a");
        set(q,"now",START+WEEK,"round",obj(),"smart",false);
        assert node(Native.health(history,q),"A").getInt("count")==2015;
        for (JSONArray scope:new JSONArray[]{scope("library-2","wifi",true),scope("library-1","mobile",true),
                scope("library-1","wifi",false)}) {
            set(q,"scope",scope,"round",obj("A",400));
            report=Native.health(history,q);
            assert node(report,"A").getInt("count")==1 && report.getJSONObject("nodes").length()==1;
            history=save(report);
        }
        set(q,"scope",scope("library-1","wifi",true),"round",obj());
        assert node(Native.health(history,q),"A").getInt("count")==2015;
        set(q,"endpoints",obj("A","replaced","renamed","server-b","C","server-c"));
        report=Native.health(history,q);
        assert report.getJSONObject("nodes").length()==1 && node(report,"C").getInt("count")==2015;
        set(q,"now",START+2*WEEK);
        assert Native.health(history,q).getJSONObject("history").getJSONObject("records").length()==0;
    }
    private static void abnormalities() throws Exception {
        JSONObject q=query(), first=Native.health(EMPTY,q);
        byte[] history=save(first);
        for (Object badTime:new Object[]{-1,4_294_967_296L,START+0.5,"invalid"}) {
            set(q,"now",badTime);
            JSONObject r=Native.health(history,q);
            assert r.getString("pick").isEmpty() && java.util.Arrays.equals(save(r),history);
        }
        set(q,"now",START+29);
        assert node(Native.health(history,q),"A").getInt("count")==1;
        set(q,"now",START+30);
        assert node(Native.health(history,q),"A").getInt("count")==2;
        for (Object ms:new Object[]{-2,65536,Long.MAX_VALUE,4.75,"5",JSONObject.NULL}) {
            set(q,"round",obj("A",ms,"B",40));
            JSONObject r=Native.health(history,q);
            assert !r.getBoolean("retry") && r.getString("pick").isEmpty() : ms;
            assert java.util.Arrays.equals(save(r),history) : ms;
        }
        set(q,"round",obj("A",100,"Stale",10));
        assert java.util.Arrays.equals(save(Native.health(history,q)),history);
        set(q,"round",obj("A",0,"B",-1),"confirmed",true);
        JSONObject down=Native.health(history,q);
        assert down.getBoolean("outage") && !down.getBoolean("retry") && down.getString("pick").isEmpty();
        assert java.util.Arrays.equals(save(down),history);
    }
    private static void choices() throws Exception {
        JSONObject q=query();
        for (int level=0;level<=2;level++) {
            for (int fastest:new int[]{80,1000}) {
                int gap=(fastest==80 ? new int[]{60,30,12} : new int[]{250,120,50})[level];
                set(q,"level",level,"round",obj("A",fastest+gap,"B",fastest));
                assert Native.health(EMPTY,q).getString("pick").equals("A");
                set(q,"round",obj("A",fastest+gap+1,"B",fastest));
                assert Native.health(EMPTY,q).getString("pick").equals("B");
            }
        }
        // A momentary slowdown after twelve stable rounds should only cause
        // the sensitive strategy to move. Never act on an unconfirmed timeout.
        byte[] history=EMPTY;
        for (int i=0;i<12;i++) {
            set(q,"now",START+i*300,"round",obj("A",80,"B",80));
            history=save(Native.health(history,q));
        }
        set(q,"now",START+3600,"round",obj("A",120,"B",80));
        for (int level=0;level<=2;level++) {
            set(q,"level",level);
            assert Native.health(history,q).getString("pick").equals(level==2?"B":"A");
        }
        set(q,"round",obj("A",-1,"B",80));
        JSONObject retry=Native.health(history,q);
        assert retry.getBoolean("retry") && retry.getString("pick").isEmpty();
        set(q,"confirmed",true,"now",START+3612);
        assert Native.health(save(retry),q).getString("pick").equals("B");
        set(q,"round",obj("A",60,"B",80));
        assert Native.health(save(retry),q).getString("pick").equals("A");
        set(q,"smart",false,"round",obj("A",-1,"B",80));
        assert Native.health(history,q).getString("pick").isEmpty();
    }
    private static void guards() throws Exception {
        NodeHealth.Link wifi=new NodeHealth.Link("wifi",1);
        assert wifi.same(new NodeHealth.Link("wifi",1)) && !wifi.same(new NodeHealth.Link("mobile",1));
        assert !wifi.same(new NodeHealth.Link("wifi",2)) && new NodeHealth.Link("offline",0).offline();
        Measures tests=new Measures(null);
        int epoch=tests.revision();
        assert !tests.handover(wifi,1000) && tests.stable(1000);
        tests.delays.put("B",80);
        assert !tests.handover(wifi,2000) && tests.revision()==epoch && tests.delays.size()==1;
        assert tests.handover(new NodeHealth.Link("wifi",2),3000);
        assert tests.revision()!=epoch && tests.delays.isEmpty();
        assert !tests.stable(10999) && tests.stable(11000);
        assert tests.handover(new NodeHealth.Link("offline",0),12000) && !tests.stable(20000);
        assert tests.handover(new NodeHealth.Link("mobile",3),21000);
        assert !tests.stable(28999) && tests.stable(29000);
        JSONObject sub=obj("node","A","group","Main");
        JSONObject group=obj("name","Main","type","select","proxies",new JSONArray().put("A").put("B"));
        JSONObject cfg=obj("proxies",new JSONArray().put(obj("name","A","type","http")).put(obj("name","B","type","http")),
                "proxy-groups",new JSONArray().put(group));
        Profile profile=new Profile("profile",bytes(cfg),sub);
        NodeHealth.Snapshot snapshot=new NodeHealth.Snapshot(profile,
                obj("A",obj("score",70,"median",25),"B",obj("score",98,"median",48)));
        assert snapshot.order(profile,"B")<snapshot.order(profile,"A");
        assert snapshot.order(profile,"unknown")==Integer.MAX_VALUE;
        assert snapshot.order(new Profile("other",bytes(cfg),sub),"B")==Integer.MAX_VALUE;
        assert !Measures.eligible(profile,sub,"Main","B",false);
        set(sub,"smart",true);
        assert Measures.eligible(profile,sub,"Main","B",false);
        assert !Measures.eligible(profile,sub,"Main","removed",false);
        assert !Measures.eligible(profile,sub,"stale","B",false);
        set(sub,"exclude","b");
        assert !Measures.eligible(profile,sub,"Main","B",false);
        sub.remove("exclude");
        set(group,"type","url-test");
        assert !Measures.eligible(new Profile("profile",bytes(cfg),sub),sub,"Main","B",false);
    }
    static void run() throws Exception {
        week();
        abnormalities();
        choices();
        guards();
        System.out.println("Node health: 2016 consecutive rounds, isolation, strategies and handovers passed");
    }
}
