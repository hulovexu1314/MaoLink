package io.maolink.app;

import org.json.JSONObject;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.Locale;
import static io.maolink.app.Util.*;

// User-provided HTTPS subscriptions only. Only known numeric counters are
// retained. Missing usage is distinct from zero and from the login account.
final class PlanUsage {
    static JSONObject parse(String value) {
        JSONObject data=obj();
        if (value==null || value.length()>2048) return data;
        HashSet<String> seen=new HashSet<>();
        for (String part:value.split(";")) {
            int pos=part.indexOf('=');
            if (pos<1) continue;
            String key=part.substring(0,pos).trim().toLowerCase(Locale.ROOT);
            if (!key.equals("upload") && !key.equals("download") && !key.equals("total") && !key.equals("expire"))
                continue;
            String digits=part.substring(pos+1).trim();
            // A blank expiry or duplicate value does not invalidate other fields.
            if (!seen.add(key)) { data.remove(key); continue; }
            if (!digits.matches("[0-9]+")) continue;
            try { set(data,key,Long.parseLong(digits)); }
            catch (NumberFormatException ignored) { }
        }
        return data;
    }
    final long used,total,expiry;
    final ArrayList<String> warnings=new ArrayList<>();
    PlanUsage(JSONObject item,long now) {
        JSONObject data="url".equals(item.optString("kind"))?object(item,"usage"):obj();
        long up=data.optLong("upload",-1), down=data.optLong("download",-1);
        used=up>=0 && down>=0 && up<=Long.MAX_VALUE-down ? up+down : -1;
        total=data.optLong("total");
        long at=data.optLong("expire");
        expiry=at>0 && at<=253402300799L ? at*1000 : at>=1000000000000L && at<=253402300799999L ? at : 0;
        if (expiry>0 && expiry<=now+7*86400000L) warnings.add(expiry<=now?"已到期":"即将到期");
        if (total>0 && used>=total-total/10) warnings.add(used>=total?"已用尽":"流量不足");
    }
    String summary() {
        ArrayList<String> parts=new ArrayList<>(warnings);
        if (total>0 && used>=0) parts.add("剩余 "+fmt(Math.max(0,total-used))+" / "+fmt(total));
        else if (used>=0) parts.add("已用 "+fmt(used));
        else if (total>0) parts.add("总量 "+fmt(total));
        if (expiry>0) parts.add(date("yyyy-MM-dd",expiry)+" 到期");
        return String.join("  ·  ",parts);
    }
    static String summary(JSONObject item) { return new PlanUsage(item,System.currentTimeMillis()).summary(); }
    static boolean warning(JSONObject item) { return !new PlanUsage(item,System.currentTimeMillis()).warnings.isEmpty(); }
}
