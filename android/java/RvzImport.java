package org.laststory.nativeport;

import java.io.File;
import java.io.IOException;

/** Reads through the picker's temporary read-only descriptor on the import worker. */
final class RvzImport {
    interface Listener {
        void progress(long done, long total) throws IOException;
    }

    static {
        System.loadLibrary("rvzimport");
    }

    private RvzImport() {}

    static void extract(int fd, File staging, Listener listener) throws IOException {
        if (fd < 0 || listener == null || staging == null) throw new IOException("Cannot open the RVZ.");
        readImage(fd, staging.getAbsolutePath(), listener);
    }

    private static native void readImage(int fd, String path, Listener listener) throws IOException;
}
