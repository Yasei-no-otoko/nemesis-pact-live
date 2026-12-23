package android.os;

public final class Build {
    public static final class VERSION {
        // Mutable so one JVM can drive both dynamic receiver registration paths.
        public static int SDK_INT;
    }
}
