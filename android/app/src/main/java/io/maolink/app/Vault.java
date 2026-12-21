package io.maolink.app;

import android.content.Context;
import android.security.keystore.KeyGenParameterSpec;
import android.security.keystore.KeyProperties;
import android.util.AtomicFile;
import java.io.*;
import java.security.KeyStore;
import java.util.Arrays;
import javax.crypto.Cipher;
import javax.crypto.KeyGenerator;
import javax.crypto.SecretKey;
import javax.crypto.spec.GCMParameterSpec;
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
            if (new File(root,"catalog.bin").exists()) throw new IllegalArgumentException("本机密钥已失效，未覆盖原有订阅");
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
        if (!name.matches("catalog|traffic|[0-9a-f]{32}")) throw new IllegalArgumentException("无效的本机数据项");
        return new AtomicFile(new File(root,name + ".bin"));
    }
    synchronized byte[] get(String name) throws Exception {
        byte[] blob;
        try { blob = read(file(name).openRead(), LIMIT * 2 + 64); }
        catch (FileNotFoundException missing) {
            if ("catalog".equals(name) || "traffic".equals(name)) return bytes("{}");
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
    synchronized void prune(java.util.Set<String> referenced) {
        File[] all = root.listFiles();
        if (all == null) return;
        for (File f : all) {
            String name = f.getName();
            if (name.matches("[a-f0-9]{32}\\.bin") && !referenced.contains(name.substring(0,32)))
                discard(name.substring(0,32));
        }
    }
}
