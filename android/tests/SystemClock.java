// Host-only substitute for the Android elapsed time source.
package android.os;

public final class SystemClock {
    public static long elapsedRealtime() { return System.nanoTime()/1000000; }
}
