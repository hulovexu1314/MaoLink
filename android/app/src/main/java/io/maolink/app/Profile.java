package io.maolink.app;

import java.text.Normalizer;
import java.util.*;
import java.util.regex.Pattern;
import org.json.JSONArray;
import org.json.JSONObject;
import static io.maolink.app.Util.*;

final class Profile {
    final byte[] config;
    final String blob;
    final Map<String,String> protocols = new LinkedHashMap<>();
    final JSONObject endpoints = obj();
    final Map<String,List<String>> groups = new LinkedHashMap<>();
    final Set<String> automatic = new HashSet<>();
    private final JSONObject aliases;
    private final Set<String> unavailable = new HashSet<>();
    final int skipped, rules;
    String preferred;
    Profile(String blob, byte[] data, JSONObject entry) throws Exception {
        this.blob = blob;
        config = data;
        JSONObject doc = json(data);
        skipped = doc.optInt("_skipped");
        rules = array(doc,"rules").length();
        JSONArray proxies = doc.getJSONArray("proxies");
        for (int i=0;i<proxies.length();i++) {
            JSONObject n = proxies.getJSONObject(i);
            String type = n.getString("type");
            set(endpoints,n.getString("name"),new JSONArray().put(type).put(n.optString("server")).put(n.optInt("port")));
            protocols.put(n.getString("name"), type.equals("anytls") ? "AnyTLS" : type.toUpperCase(Locale.ROOT));
        }
        JSONArray selectors = doc.getJSONArray("proxy-groups");
        for (int i=0;i<selectors.length();i++) {
            JSONObject g = selectors.getJSONObject(i);
            String name = g.getString("name"), type = g.getString("type");
            if (!type.equals("select") && !type.equals("url-test")) continue;
            if (type.equals("url-test")) automatic.add(name);
            else if (preferred == null) preferred = name;
            List<String> choices = new ArrayList<>();
            JSONArray members = g.getJSONArray("proxies");
            for (int k=0;k<members.length();k++) choices.add(members.getString(k));
            groups.put(name,choices);
        }
        if (groups.isEmpty() || protocols.isEmpty()) throw new IllegalArgumentException("订阅没有可用的代理组");
        if (preferred == null) preferred = groups.keySet().iterator().next();
        // A profile belongs to one committed exclusion list. Keep user-facing
        // names stable across edits, and substitute aliases only at the core.
        Set<String> omitted = automatic.isEmpty() ? Collections.emptySet() : excluded(entry);
        JSONObject projection = selectors.length()==1 && omitted.isEmpty() ? obj() : Native.automaticChoices(config,omitted);
        aliases = object(projection,"aliases");
        JSONArray dead = array(projection,"unavailable");
        for (int i=0;i<dead.length();i++) unavailable.add(dead.getString(i));
        for (String group : automatic)
            groups.get(group).removeIf(name -> runtimeChoice(group,name).isEmpty());
    }
    String group(JSONObject entry) {
        String group = entry.optString("group",entry.optString("primary"));
        return groups.containsKey(group) ? group : preferred;
    }
    String runtimeChoice(String group,String name) {
        return automatic.contains(group) ? aliases.optString(name,name) : name;
    }
    boolean allowed(String group,String name,boolean strict) {
        return !strict || !ConnectionPolicy.directTarget(name) && !unavailable.contains(runtimeChoice(group,name));
    }
    String first(String group,boolean strict) {
        for (String name : groups.get(group))
            if (!strict || allowed(group,name,true) && !name.equals("REJECT") && !name.equals("REJECT-DROP"))
                return name;
        return "";
    }
    String selected(JSONObject entry,boolean strict) {
        String group = group(entry);
        String choice = entry.optString("node");
        if (groups.get(group).contains(choice) && allowed(group,choice,strict)) return choice;
        return automatic.contains(group) ? "" : first(group,strict);
    }
    boolean strictSelectionAvailable(JSONObject entry) {
        return !selected(entry,true).isEmpty() || !first(group(entry),true).isEmpty();
    }
    // Migrate only old smart selections. Keep manual choices and the filtering terms.
    void normalizeSelection(JSONObject entry) {
        String group=group(entry), node=selected(entry,false);
        if (automatic.isEmpty()) return;
        boolean smart=entry.optBoolean("smart");
        entry.remove("smart");
        if (automatic.contains(group)) {
            if (!node.equals(entry.optString("node"))) set(entry,"node",node);
        } else if (smart && protocols.containsKey(node)) {
            for (String member:groups.get(group)) if (automatic.contains(member)) {
                set(entry,"node",member);
                return;
            }
            if (automatic.size()==1) set(entry,"group",automatic.iterator().next(),"node","");
        }
    }
    String type(String name) {
        if (protocols.containsKey(name)) return protocols.get(name);
        if (name.equals("DIRECT")) return "直连";
        if (name.startsWith("REJECT")) return "拒绝";
        return "代理组";
    }
    static String normalized(String value) {
        return Normalizer.normalize(value,Normalizer.Form.NFKC).toUpperCase(Locale.ROOT);
    }
    Set<String> excluded(JSONObject entry) {
        String terms = entry.optString("exclude");
        Set<String> result = new HashSet<>();
        if (terms.isEmpty()) return result;
        List<Pattern> patterns = new ArrayList<>();
        for (String t : normalized(terms).split("[,，;；、\\n]+")) {
            if (t.trim().isEmpty()) continue;
            String label = t.trim(), pattern = Pattern.quote(label);
            if (label.equals("香港") || label.equals("HK")) pattern = "香港|(?<![A-Z])HK(G)?(?![A-Z])|HONG[ -]?KONG";
            else if (label.equals("日本") || label.equals("JP")) pattern = "日本|(?<![A-Z])JP(N)?(?![A-Z])|JAPAN";
            else if (label.equals("美国") || label.equals("US")) pattern = "美国|美國|(?<![A-Z])US(A)?(?![A-Z])|UNITED STATES";
            else if (label.equals("新加坡") || label.equals("SG")) pattern = "新加坡|(?<![A-Z])SG(P)?(?![A-Z])|SINGAPORE";
            patterns.add(Pattern.compile(pattern));
            if (patterns.size() >= 64) break;
        }
        for (String name : protocols.keySet()) {
            String label = normalized(name);
            for (Pattern p : patterns) if (p.matcher(label).find()) { result.add(name); break; }
        }
        return result;
    }
    static JSONObject entry(JSONObject state, String id) {
        JSONArray entries = array(state,"subscriptions");
        for (int i=0;i<entries.length();i++) {
            JSONObject item = entries.optJSONObject(i);
            if (item != null && item.optString("id").equals(id)) return item;
        }
        return null;
    }
    static JSONObject active(JSONObject state) {
        JSONObject sub = entry(state, state.optString("active"));
        return sub == null ? obj() : sub;
    }
    static JSONObject bySource(JSONObject state, String type, String origin) {
        JSONArray entries = array(state,"subscriptions");
        for (int i=0;i<entries.length();i++) {
            JSONObject item = entries.optJSONObject(i);
            if (item != null && item.optString("kind").equals(type) && item.optString("origin").equals(origin)) return item;
        }
        return null;
    }
}
