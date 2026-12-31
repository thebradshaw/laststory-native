package org.laststory.nativeport;

import java.io.BufferedOutputStream;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.file.Files;
import java.nio.file.LinkOption;
import java.nio.file.Path;
import java.util.zip.Deflater;
import java.util.zip.ZipEntry;
import java.util.zip.ZipOutputStream;

/** Timing-only export for a finished or interrupted suite. Never walk a pass
 * directory: it can also hold private game data, including the trial NAND. */
final class BenchmarkArchive {
    private static final LinkOption NO_LINK = LinkOption.NOFOLLOW_LINKS;
    private static final int SUMMARY = 128 * 1024, TEXT = 64 * 1024;

    private BenchmarkArchive() {}

    // The activity result can precede SDL teardown. Verify that the writer
    // released its lock before counting, copying or deleting its cache.
    static int preparedSources(File dir) throws InterruptedException {
        for (int i = 0; i < 8; ++i) {
            try {
                TraceArchive.inspect(dir);
                File sources = new File(dir, "gx-es-v2/sources2");
                if (!Files.isDirectory(sources.toPath(), NO_LINK)) return 0;
                File[] entries = sources.listFiles();
                if (entries == null) return 0;
                int count = 0;
                for (File file : entries)
                    if (file.getName().matches("[0-9a-f]{16}[.]src") &&
                            Files.isRegularFile(file.toPath(), NO_LINK) && file.length() > 2)
                        ++count;
                return count >= 64 ? count : 0;  // Same floor as shader_bootstrap.h
            } catch (IOException busy) {
                if (i < 7) Thread.sleep(250);
            }
        }
        return 0;
    }

    // Run only after the last scored pass. Retain verified shader source pairs
    // from preparation, never driver binaries, logs, measured state or saves.
    // Cache eviction or a full disk must not invalidate a finished benchmark.
    static int retainPrepared(File preparation, File cache) {
        int copied = 0;
        try {
            Path from = preparation.toPath().resolve("gx-es-v2");
            if (!Files.isDirectory(from, NO_LINK) ||
                    !Files.isDirectory(from.resolve("sources2"), NO_LINK)) return 0;
            File[] entries = from.resolve("sources2").toFile().listFiles();
            if (entries == null || !Files.isDirectory(cache.toPath(), NO_LINK)) return 0;
            Path target = cache.toPath();
            for (String part : new String[]{"gx-es-v2", "sources2"}) {
                target = target.resolve(part);
                if (!Files.exists(target, NO_LINK)) Files.createDirectory(target);
                if (!Files.isDirectory(target, NO_LINK)) return 0;
            }
            for (File entry : entries) {
                String name = entry.getName();
                Path src = entry.toPath(), dst = target.resolve(name);
                if (!name.matches("[0-9a-f]{16}[.]src") || Files.exists(dst, NO_LINK)
                        || !Files.isRegularFile(src, NO_LINK)) continue;
                long size = Files.size(src);
                if (size < 3 || size > 2 * 1024 * 1024) continue;
                byte[] data = Files.readAllBytes(src);
                long hash = 0xcbf29ce484222325L; // video.cpp plain_hash
                int split = -1;
                for (int i = 0; i < data.length; i++) {
                    hash = (hash ^ (data[i] & 255L)) * 0x100000001b3L;
                    if (data[i] == 0 && split < 0) split = i;
                }
                if (split <= 0 || split + 1 >= data.length ||
                        !String.format(java.util.Locale.ROOT, "%016x.src", hash).equals(name)) continue;
                Path tmp = Files.createTempFile(target, ".prepared-", ".tmp");
                try {
                    Files.write(tmp, data);
                    Files.move(tmp, dst);
                    copied++;
                } finally {
                    Files.deleteIfExists(tmp);
                }
            }
        } catch (IOException | SecurityException ignored) { /* optional cache */ }
        return copied;
    }

    static void write(File suite, OutputStream out) throws IOException {
        Path dir = suite.toPath(), summary = dir.resolve("summary.txt");
        if (!Files.isDirectory(dir, NO_LINK) || !Files.isRegularFile(summary, NO_LINK))
            throw new IOException("No benchmark summary.");
        long size = Files.size(summary);
        if (size == 0 || size > SUMMARY) throw new IOException("Invalid benchmark summary size.");
        byte[] buffer = new byte[65536];
        try (ZipOutputStream zip = new ZipOutputStream(new BufferedOutputStream(out, buffer.length))) {
            zip.setLevel(Deflater.BEST_SPEED);
            add(zip, summary, "summary.txt", size, buffer);
            for (int i = 0; i < 6; ++i) {
                String name = "pass" + i;
                Path pass = dir.resolve(name);
                if (!Files.isDirectory(pass, NO_LINK)) continue;
                text(zip, pass.resolve("meta.txt"), name + "/metadata.txt", buffer);
                text(zip, pass.resolve("events.tsv"), name + "/events.tsv", buffer);
                TraceArchive.addBenchmarkTimings(pass.toFile(), zip, name + "/", buffer);
            }
        }
    }

    private static void text(ZipOutputStream zip, Path path, String name, byte[] buffer) throws IOException {
        if (!Files.isRegularFile(path, NO_LINK)) return;
        long size = Files.size(path);
        if (size > 0 && size <= TEXT) add(zip, path, name, size, buffer);
    }

    private static void add(ZipOutputStream zip, Path path, String name, long size, byte[] buffer)
            throws IOException {
        try (InputStream input = Files.newInputStream(path, NO_LINK)) {
            zip.putNextEntry(new ZipEntry(name));
            while (size > 0) {
                int count = input.read(buffer, 0, (int) Math.min(buffer.length, size));
                if (count <= 0) throw new IOException("Short benchmark file.");
                zip.write(buffer, 0, count);
                size -= count;
            }
            if (input.read() != -1) throw new IOException("Benchmark changed during export.");
            zip.closeEntry(); // ZipOutputStream emits the CRC of the streamed bytes.
        }
    }
}
