package io.maolink.app;

import org.json.JSONArray;
import org.json.JSONObject;
import static io.maolink.app.Util.*;

final class RoutingExtra {
    private static Profile fixture(String type,String server,int port) throws Exception {
        JSONObject node=obj("name","A","type",type,"server",server,"port",port);
        JSONObject group=obj("name","Main","type","select","proxies",new JSONArray().put("A"));
        return new Profile(id(),bytes(obj("proxies",new JSONArray().put(node),
                "proxy-groups",new JSONArray().put(group))),obj());
    }
    static void run() throws Exception {
        Profile original=fixture("http","192.0.2.1",3128);
        JSONObject pin=(JSONObject)ServiceRouting.bind(original,"NODE:A");
        assert pin.getString("endpointId").equals("01daaa442c7e0ff3147c0a56d6f2cfc89a3b3817d1438c16f7693800023ee216");
        assert ServiceRouting.bind(original,"GROUP:Main").equals("GROUP:Main");
        assert !ServiceRouting.stale(original,"NODE:A"); // initial name-only preview
        assert !ServiceRouting.stale(fixture("http","192.0.2.1",3128),pin);
        assert ServiceRouting.stale(fixture("http","192.0.2.2",3128),pin);
        assert ServiceRouting.stale(fixture("socks5","192.0.2.1",3128),pin);
        assert ServiceRouting.stale(fixture("http","192.0.2.1",3129),pin);
        assert ServiceRouting.stale(null,pin);
        assert !ServiceRouting.unavailable(original,obj("video","GROUP:Main","dev","NODE:A","ai",pin));
        assert ServiceRouting.unavailable(original,obj("video","GROUP:removed"));
        assert ServiceRouting.unavailable(original,obj("games","NODE:removed"));
        assert ServiceRouting.unavailable(fixture("http","192.0.2.9",3128),obj("ai",pin));
        JSONObject state=obj("policy",obj("services",obj("ai",pin)));
        JSONObject snapshot=LocalVersions.version(state,obj("name","demo","kind","text","id",id(),"blob",id()),id(),true);
        LocalVersions.push(state,snapshot);
        set(state,"policy",obj());
        JSONObject restored=LocalVersions.services(copy(state),snapshot).getJSONObject("services").getJSONObject("ai");
        assert !ServiceRouting.stale(original,restored);
        assert ServiceRouting.stale(fixture("http","203.0.113.5",3128),restored);
        assert !restored.toString().contains("192.0.2.1");

        assert ConnectionPolicy.protectionError(obj(),29,true,true).isEmpty();
        assert !ConnectionPolicy.protectionError(obj(),29,true,false).isEmpty();
        assert !ConnectionPolicy.protectionError(obj(),29,false,true).isEmpty();
        for (String scope:new String[]{"include","exclude"}) {
            JSONObject partial=obj("allowDirectFallback",true,"applicationMode",scope,
                    "applicationPackages",new JSONArray().put("org.example.app"));
            assert ConnectionPolicy.protectionError(partial,35,true,false).isEmpty();
            assert !ConnectionPolicy.protectionError(partial,35,true,true).isEmpty();
            set(partial,"applicationPackages",new JSONArray().put(JSONObject.NULL));
            try {
                ConnectionPolicy.applications(partial,"io.maolink.app",35,true,false);
                throw new AssertionError("non-string package accepted");
            } catch (IllegalArgumentException expected) {}
        }
        // An unlock callback cannot stop a later connection or start a
        // different profile, even if the visible on/off state is unchanged.
        assert ConnectionPolicy.sameTileRequest(App.ON,App.ON,10,10,original,original);
        assert !ConnectionPolicy.sameTileRequest(App.ON,App.ON,10,12,original,original);
        assert !ConnectionPolicy.sameTileRequest(App.OFF,App.OFF,10,10,original,null);
        assert !ConnectionPolicy.sameTileRequest(App.STARTING,App.STARTING,10,10,original,original);
        assert !ConnectionPolicy.sameTileRequest(App.OFF,App.ON,10,10,original,original);
        System.out.println("PASS Android endpoint binding, service backup, VPN scope, lockdown and tile revisions");
    }
}
