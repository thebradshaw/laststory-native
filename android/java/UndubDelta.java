package org.laststory.nativeport;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.RandomAccessFile;

/** Decode one document into the private staging tree, never onto the US files. */
final class UndubDelta {
    static { System.loadLibrary("rvzimport"); }

    private final byte[] buffer = new byte[256 << 10];
    private final RandomAccessFile base;
    private final InputStream patch;
    private final FileOutputStream out;
    private final UndubFiles.Progress progress;
    private final long expected, limit;
    private long consumed, written;

    private UndubDelta(RandomAccessFile base, InputStream patch, FileOutputStream out,
                       UndubFiles.Progress progress, long expected, long limit) {
        this.base = base;
        this.patch = patch;
        this.out = out;
        this.progress = progress;
        this.expected = expected;
        this.limit = limit;
    }

    static void apply(File source, InputStream patch, File dest, UndubFiles.Progress progress,
                      long expected, long remaining) throws IOException {
        long room = dest.getParentFile().getUsableSpace() - (32L << 20);
        try (RandomAccessFile base = new RandomAccessFile(source, "r");
             FileOutputStream out = new FileOutputStream(dest)) {
            UndubDelta job = new UndubDelta(base, patch, out, progress, expected,
                    Math.min(Math.min(remaining, room), 2L << 30));
            if (!job.decode(base.length(), job.buffer) || (expected >= 0 && job.consumed != expected))
                throw new IOException("Cannot patch " + source.getName()
                        + ". Check the extracted UNDUB v1.2 patch and your original US game.");
        }
    }

    private native boolean decode(long length, byte[] bytes) throws IOException;

    // Called from delta.c. Negative offset means more patch input.
    private int read(long offset) throws IOException {
        progress.check();
        if (offset < 0) {
            int n = patch.read(buffer);
            if (n > 0) consumed += n;
            if (consumed >= (4L << 30) || (expected >= 0 && consumed > expected))
                throw new IOException("Invalid patch size.");
            return n;
        }
        base.seek(offset);
        int n = (int)Math.min(buffer.length, base.length() - offset);
        base.readFully(buffer, 0, n);
        return n;
    }

    private void write(int n) throws IOException {
        progress.check();
        if ((written += n) > limit) throw new IOException("Not enough space or unexpected patched file size.");
        out.write(buffer, 0, n);
    }
}
