package io.maolink.app;

import android.content.Context;
import android.security.keystore.KeyGenParameterSpec;
import android.security.keystore.KeyProperties;
import android.util.AtomicFile;
import java.io.*;
import java.security.KeyStore;
import java.util.HashSet;
import java.util.Set;
import javax.crypto.Cipher;
import javax.crypto.KeyGenerator;
import javax.crypto.SecretKey;
import javax.crypto.spec.GCMParameterSpec;
import org.json.JSONArray;
import org.json.JSONObject;
import static io.maolink.app.Util.*;

// A profile and its catalog entry have separate lifetimes. The new encrypted
// blob is committed before the catalog is switched; failure preserves the old one.
final class Vault {
    private static final String KEY = "MaoLink.local.v1";
    private final File root;
    private final SecretKey key;
    Vault(Context context) throws Exception {
        root = new File(context.getNoBackupFilesDir(), "profiles");
        if (!root.isDirectory() && !root.mkdirs()) throw new IOException();
        KeyStore ks = KeyStore.getInstance("AndroidKeyStore");
        ks.load(null);
        SecretKey existing = (SecretKey)ks.getKey(KEY, null);
        if (existing == null) {
            if (hasProfileFiles(root)) throw new IllegalArgumentException("本机密钥已失效，未覆盖原有订阅");
            KeyGenerator generator = KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES, "AndroidKeyStore");
            generator.init(new KeyGenParameterSpec.Builder(KEY,
                    KeyProperties.PURPOSE_ENCRYPT | KeyProperties.PURPOSE_DECRYPT)
                    .setBlockModes(KeyProperties.BLOCK_MODE_GCM)
                    .setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE).setKeySize(256).build());
            existing = generator.generateKey();
        }
        key = existing;
    }
    private AtomicFile file(String name) {
        if (!name.matches("catalog|traffic|health|[0-9a-f]{32}")) throw new IllegalArgumentException("无效的本机数据项");
        return new AtomicFile(new File(root,name + ".bin"));
    }
    synchronized byte[] get(String name) throws Exception {
        byte[] blob;
        try { blob = read(file(name).openRead(), LIMIT * 2 + 64); }
        catch (FileNotFoundException missing) {
            if ("traffic".equals(name) || "health".equals(name)) return bytes("{}");
            if ("catalog".equals(name)) throw missing;
            throw new IllegalArgumentException("此份订阅的本机缓存已丢失，请重新导入");
        }
        if (blob.length < 29 || blob[0] != 1) throw new IllegalArgumentException("数据版本或内容无效");
        Cipher c = Cipher.getInstance("AES/GCM/NoPadding");
        c.init(Cipher.DECRYPT_MODE, key, new GCMParameterSpec(128,blob,1,12));
        c.updateAAD(bytes(name));
        return c.doFinal(blob,13,blob.length-13);
    }
    synchronized void save(String name, byte[] value) throws Exception {
        if (value.length > LIMIT * 2) throw new IllegalArgumentException("本机数据超出限制");
        Cipher c = Cipher.getInstance("AES/GCM/NoPadding");
        c.init(Cipher.ENCRYPT_MODE,key);
        c.updateAAD(bytes(name));
        byte[] encoded = c.doFinal(value);
        byte[] iv = c.getIV();
        if (iv.length != 12) throw new IOException();
        AtomicFile f = file(name);
        FileOutputStream out = f.startWrite();
        try {
            out.write(1); out.write(iv); out.write(encoded);
            out.getFD().sync();
            f.finishWrite(out);
        } catch (Exception failed) { f.failWrite(out); throw failed; }
    }
    synchronized void discard(String id) {
        if (id.matches("[0-9a-f]{32}")) file(id).delete();
    }
    // An open failure alone doesn't distinguish a first launch from an
    // inaccessible catalog. Keep AtomicFile backups and pending writes intact.
    static boolean hasProfileFiles(File root) throws IOException {
        String[] files = root.list();
        if (files == null) throw new IOException("无法读取订阅目录");
        for (String name : files)
            if (name.matches("(catalog|[0-9a-f]{32})\\.bin(\\.bak|\\.new)?")) return true;
        return false;
    }
    synchronized JSONObject loadCatalog() throws Exception {
        JSONObject catalog;
        try { catalog = json(get("catalog")); }
        catch (FileNotFoundException missing) {
            if (hasProfileFiles(root)) throw missing;
            return obj();
        }
        // Settings-only catalogs may predate the first import. Never treat a
        // missing or malformed list as permission to remove unreferenced blobs.
        if (!catalog.has("subscriptions") && !catalog.has("active")) return catalog;
        Set<String> referenced = references(catalog);
        prune(referenced);
        return catalog;
    }
    static Set<String> references(JSONObject catalog) throws IOException {
        JSONArray entries = catalog.optJSONArray("subscriptions");
        if (entries == null) throw new IOException("订阅索引缺少列表");
        Set<String> referenced = new HashSet<>(), ids = new HashSet<>();
        for (int i=0;i<entries.length();i++) {
            JSONObject item = entries.optJSONObject(i);
            if (item == null || !(item.opt("id") instanceof String) || item.optString("id").isEmpty() ||
                    !ids.add(item.optString("id"))) throw new IOException("订阅索引条目无效");
            if (!item.has("blob") && "account".equals(item.optString("kind"))) continue;
            String blob = item.optString("blob");
            if (!(item.opt("blob") instanceof String) || !blob.matches("[0-9a-f]{32}") || !referenced.add(blob))
                throw new IOException("订阅索引引用无效");
        }
        if (catalog.has("active") && !ids.contains(catalog.optString("active")))
            throw new IOException("订阅索引选择无效");
        if (catalog.has("localVersions")) {
            JSONArray versions=catalog.optJSONArray("localVersions");
            if (versions==null || versions.length()>LocalVersions.MANUAL+LocalVersions.AUTO)
                throw new IOException("备份索引无效");
            for (int i=0;i<versions.length();i++) {
                JSONObject v=versions.optJSONObject(i);
                if (v==null || !(v.opt("blob") instanceof String) || !v.optString("blob").matches("[0-9a-f]{32}") ||
                        !referenced.add(v.optString("blob"))) throw new IOException("备份引用无效");
            }
        }
        return referenced;
    }
    private void prune(Set<String> referenced) {
        File[] all = root.listFiles();
        if (all == null) return;
        for (File f : all) {
            String name = f.getName();
            if (name.matches("[a-f0-9]{32}\\.bin") && !referenced.contains(name.substring(0,32)))
                discard(name.substring(0,32));
        }
    }
}
