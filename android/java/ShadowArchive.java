package org.laststory.nativeport;

import java.io.BufferedOutputStream;
import java.io.File;
import java.io.IOException;
import java.io.OutputStream;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.channels.FileChannel;
import java.nio.channels.FileLock;
import java.nio.channels.OverlappingFileLockException;
import java.nio.file.Files;
import java.nio.file.LinkOption;
import java.nio.file.Path;
import java.nio.file.StandardOpenOption;
import java.util.zip.Deflater;
import java.util.zip.ZipEntry;
import java.util.zip.ZipOutputStream;

/** Export the local shadow ring independently of gameplay timing and image traces. */
final class ShadowArchive {
    private static final int HEADER = 64, PREFIX = 16, SLOTS = 48, STRIDE = 131072;
    private static final int SIZE = HEADER + SLOTS * STRIDE;
    private static final String BAD = "The shadow replay is incomplete. Capture another run.";
    final long session;
    final int updates;
    final long skipped;

    private ShadowArchive(long session, int updates, long skipped) {
        this.session = session;
        this.updates = updates;
        this.skipped = skipped;
    }

    // Only show messages written for the launcher, never a provider's internal path.
    static final class Problem extends IOException {
        Problem(String message) { super(message); }
    }

    static ShadowArchive inspect(File root) throws IOException {
        return read(root, 0, null);
    }

    static void write(File root, OutputStream output, long session) throws IOException {
        if (session == 0 || output == null) throw new Problem("Select the shadow replay again.");
        read(root, session, output);
    }

    private static FileLock lock(FileChannel file) throws IOException {
        try {
            FileLock held = file.tryLock(0, Long.MAX_VALUE, true);
            if (held != null) return held;
        } catch (OverlappingFileLockException busy) {
            // Another export in this process also owns the replay.
        }
        throw new Problem("Return to the launcher and wait for the game to close. Then try again.");
    }

    private static void fill(FileChannel file, ByteBuffer data, long offset) throws IOException {
        data.clear();
        while (data.hasRemaining()) {
            int count = file.read(data, offset + data.position());
            if (count <= 0) throw new Problem(BAD);
        }
        data.flip();
    }

    // The game holds a whole-file POSIX write lock. Acquire the shared lock again
    // after the document picker returns and keep it through the final ZIP entry.
    private static synchronized ShadowArchive read(File root, long expected, OutputStream out)
            throws IOException {
        Path path = new File(root, "shadow492.bin").toPath();
        if (!Files.isRegularFile(path, LinkOption.NOFOLLOW_LINKS))
            throw new Problem("No shadow replay yet.");
        try (FileChannel file = FileChannel.open(path, StandardOpenOption.READ, LinkOption.NOFOLLOW_LINKS);
             FileLock held = lock(file)) {
            if (file.size() != SIZE) throw new Problem(BAD);
            ByteBuffer h = ByteBuffer.allocate(HEADER).order(ByteOrder.LITTLE_ENDIAN);
            fill(file, h, 0);
            for (byte b : new byte[]{'T','L','S','H','4','9','2',0})
                if (h.get() != b) throw new Problem(BAD);
            long session = h.getLong(24), written = h.getLong(32);
            if (h.getInt(8) != 1 || h.getInt(12) != SLOTS || h.getInt(16) != STRIDE ||
                    h.getInt(20) != 0 || session == 0 || h.getLong(48) != 0 || h.getLong(56) != 0)
                throw new Problem(BAD);
            if (expected != 0 && session != expected)
                throw new Problem("A newer run replaced the replay. Select it again.");

            ByteBuffer prefix = ByteBuffer.allocate(PREFIX).order(ByteOrder.LITTLE_ENDIAN);
            int count = 0;
            for (int i = 0; i < SLOTS; i++) {
                fill(file, prefix, HEADER + i * STRIDE);
                long sequence = prefix.getLong();
                if (sequence == 0) continue; // Unused or interrupted before the commit marker.
                int used = prefix.getInt();
                // A process exit can leave one committed slot ahead of the header.
                if (Long.remainderUnsigned(sequence - 1, SLOTS) != i ||
                        (sequence != written + 1 && (Long.compareUnsigned(sequence, written) > 0 ||
                                Long.compareUnsigned(written - sequence, SLOTS) >= 0)) ||
                        used < PREFIX || used > STRIDE) throw new Problem(BAD);
                count++;
            }
            if (count == 0) throw new Problem("No complete shadow updates were recorded.");
            if (out != null) {
                try (ZipOutputStream zip = new ZipOutputStream(new BufferedOutputStream(out, 65536))) {
                    zip.setLevel(Deflater.BEST_SPEED);
                    zip.putNextEntry(new ZipEntry("shadow.bin"));
                    ByteBuffer chunk = ByteBuffer.allocate(65536);
                    file.position(0);
                    while (file.position() < SIZE) {
                        chunk.clear();
                        int n = file.read(chunk);
                        if (n <= 0) throw new Problem(BAD);
                        zip.write(chunk.array(), 0, n);
                    }
                    zip.closeEntry();
                }
            }
            return new ShadowArchive(session, count, h.getLong(40));
        }
    }
}
