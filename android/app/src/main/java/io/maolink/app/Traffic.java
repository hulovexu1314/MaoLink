package io.maolink.app;

import android.os.SystemClock;
import java.util.*;
import org.json.JSONArray;
import org.json.JSONObject;
import static io.maolink.app.Util.*;

/** Single writer on App.worker. Views take snapshots and never mutate the totals. */
final class Traffic {
    private final long[] down = new long[40], up = new long[40];
    private static final int RANK_SAMPLE = 4096;
    private JSONObject history = obj();
    private long start, last, totalDown, totalUp, saveAt;
    private boolean dirty;
    volatile JSONArray connections = new JSONArray();
    volatile String current = "";
    synchronized void load(Vault vault) throws Exception { history = json(vault.get("traffic")); }
    synchronized void reset() {
        Arrays.fill(down,0); Arrays.fill(up,0);
        totalDown = totalUp = 0;
        last = start = SystemClock.elapsedRealtime();
        connections = new JSONArray();
        current = "";
    }
    synchronized void end() {
        connections = new JSONArray();
        current = "";
        start = 0;
        Arrays.fill(down,0); Arrays.fill(up,0);
    }
    synchronized long seconds() { return start == 0 ? 0 : (SystemClock.elapsedRealtime()-start)/1000; }
    synchronized long[][] series() { return new long[][]{down.clone(),up.clone(),{totalDown,totalUp}}; }
    private static void add(JSONObject data, String key, long amount) {
        set(data,key,data.optLong(key)+amount);
    }
    static String host(JSONObject item) {
        JSONObject meta = object(item,"metadata");
        String host = text(meta,"host","sniffHost","destinationIP");
        return host.isEmpty() ? "—" : host;
    }
    static String route(JSONObject item) {
        JSONArray chain = array(item,"chains");
        return chain.optString(0,"—");
    }
    synchronized void update(JSONObject snapshot, boolean collect, boolean ranks) {
        long now = SystemClock.elapsedRealtime(), delta = Math.max(1,now-last);
        long d = snapshot.optLong("downloadTotal"), u = snapshot.optLong("uploadTotal");
        long bytesDown = Math.max(0,d-totalDown), bytesUp = Math.max(0,u-totalUp);
        System.arraycopy(down,1,down,0,39); System.arraycopy(up,1,up,0,39);
        down[39] = bytesDown*1000/delta;
        up[39] = bytesUp*1000/delta;
        last = now;
        totalDown = d; totalUp = u;
        JSONArray previous = connections;
        connections = array(snapshot,"connections");
        if (!collect) return;
        String day = date("yyyy-MM-dd",System.currentTimeMillis());
        JSONObject today = object(history,day);
        if (bytesDown+bytesUp > 0) {
            add(today,"download",bytesDown); add(today,"upload",bytesUp);
            set(history,day,today); dirty = true;
        }
        if (!ranks) return;
        // Only rank the first sample, but find those IDs anywhere in the
        // preceding live snapshot, including when collection was paused.
        int count = Math.min(RANK_SAMPLE,connections.length());
        Map<String,JSONObject> baseline = new HashMap<>();
        for (int i=0;i<count;i++) {
            JSONObject item = connections.optJSONObject(i);
            if (item!=null) baseline.put(item.optString("id"),null);
        }
        for (int i=0;i<previous.length();i++) {
            JSONObject item = previous.optJSONObject(i);
            if (item!=null) baseline.replace(item.optString("id"),item);
        }
        for (int i=0;i<count;i++) {
            JSONObject item = connections.optJSONObject(i);
            if (item == null) continue;
            String id = item.optString("id");
            long rx = item.optLong("download"), tx = item.optLong("upload");
            JSONObject before = baseline.put(id,item);
            long change = before == null ? rx+tx : rx+tx-before.optLong("download")-before.optLong("upload");
            if (change <= 0) continue;
            String path = "DIRECT".equals(route(item)) ? "direct" : "proxy";
            String host = host(item);
            JSONObject names = object(today,path);
            if (names.length() >= 256 && !names.has(host)) host = "其他";
            add(names,host,change);
            set(today,path,names); set(history,day,today); dirty = true;
        }
    }
    synchronized JSONObject summary(int days, String which) {
        long d=0,u=0;
        Calendar clock = Calendar.getInstance();
        JSONObject names = obj();
        JSONArray totals = new JSONArray();
        for (int i=0;i<days;i++) {
            String key = date("yyyy-MM-dd",clock.getTimeInMillis());
            JSONObject item = object(history,key);
            d += item.optLong("download"); u += item.optLong("upload");
            totals.put(obj("day",key,"download",item.optLong("download"),"upload",item.optLong("upload")));
            for (String path : new String[]{"direct","proxy"}) {
                if (!which.equals("all") && !which.equals(path)) continue;
                JSONObject group = object(item,path);
                for (Iterator<String> it = group.keys();it.hasNext();) {
                    String host = it.next(); add(names,host,group.optLong(host));
                }
            }
            clock.add(Calendar.DATE,-1);
        }
        return obj("download",d,"upload",u,"totals",totals,"names",names);
    }
    synchronized void clear(Vault vault, boolean hostsOnly) throws Exception {
        JSONObject empty = obj();
        if (hostsOnly) for (Iterator<String> it = history.keys(); it.hasNext();) {
            String day = it.next();
            JSONObject old = object(history,day);
            set(empty,day,obj("download",old.optLong("download"),"upload",old.optLong("upload")));
        }
        vault.save("traffic",bytes(empty));
        history = empty; dirty = false;
    }
    void flush(Vault vault, boolean force) throws Exception {
        byte[] data;
        synchronized (this) {
            long now = SystemClock.elapsedRealtime();
            if (!dirty || (!force && now < saveAt)) return;
            saveAt = now + 30000;
            Calendar clock = Calendar.getInstance();
            clock.add(Calendar.DATE,-29);
            String first = date("yyyy-MM-dd",clock.getTimeInMillis());
            for (Iterator<String> it = history.keys();it.hasNext();) if (it.next().compareTo(first)<0) it.remove();
            data = bytes(history);
        }
        vault.save("traffic",data);
        dirty = false;
    }
}
