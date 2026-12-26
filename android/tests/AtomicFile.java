// Host-only file adapter. The test checks the catalog and pruning logic,
// not the Android platform's atomic rename or crash recovery behavior.
package android.util;

import java.io.*;

public final class AtomicFile {
    public static boolean unavailable;
    private final File file;
    public AtomicFile(File file) { this.file = file; }
    public FileInputStream openRead() throws IOException {
        if (unavailable) throw new FileNotFoundException();
        return new FileInputStream(file);
    }
    public void delete() { file.delete(); }
    public FileOutputStream startWrite() throws IOException { return new FileOutputStream(file); }
    public void finishWrite(FileOutputStream out) throws IOException { out.close(); }
    public void failWrite(FileOutputStream out) throws IOException { out.close(); }
}
