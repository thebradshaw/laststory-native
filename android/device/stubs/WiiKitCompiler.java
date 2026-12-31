package org.laststory.nativeport;

import java.io.File;
import java.io.IOException;

/** Declaration for non-device builds only. The WiiKit edition uses device/java/. */
final class WiiKitCompiler {
    static final long RESERVE = 536870912L;
    WiiKitCompiler(File apk, File bin, File filesDir, RvzImport.Listener listener) {
        throw new AssertionError("Compiler declaration included in build");
    }
    void prepare(File game) throws IOException {
        throw new AssertionError("Compiler declaration included in build");
    }
}
