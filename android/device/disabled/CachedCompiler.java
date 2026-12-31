package org.laststory.nativeport;

import java.io.File;

/** Compile-only declaration for the portable variants without the on-device compiler. */
final class CachedCompiler {
    static String prepare(File apk, File bin, File files, File game, boolean force, RvzImport.Listener listener) {
        throw new AssertionError("Compiler declaration included in build");
    }
}
