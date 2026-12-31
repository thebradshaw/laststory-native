package org.laststory.nativeport;

import java.io.File;
import java.io.IOException;

/** Declaration for non-device builds only. The WiiKit edition uses device/java/. */
final class AotIntegrity {
    static final String IMAGE = "tls-wiikit26.so";
    static void sealOutput(File root) throws IOException {
        throw new AssertionError("Integrity declaration included in build");
    }
    static boolean valid(File game) throws IOException {
        throw new AssertionError("Integrity declaration included in build");
    }
    static boolean present(File game) {
        throw new AssertionError("Integrity declaration included in build");
    }
}
