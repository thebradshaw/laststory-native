package org.laststory.nativeport;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.OutputStream;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.Arrays;
import java.util.HashMap;
import java.util.Map;
import java.util.zip.CRC32;
import java.util.zip.ZipEntry;
import java.util.zip.ZipFile;

public final class BenchmarkArchiveTest {
    private static void check(boolean condition) {
        if (!condition) throw new AssertionError();
    }

    private static void reject(Path suite) throws IOException {
        ByteArrayOutputStream out = new ByteArrayOutputStream();
        try {
            BenchmarkArchive.write(suite.toFile(), out);
        } catch (IOException expected) {
            check(out.size() == 0);
            return;
        }
        throw new AssertionError("Exported an invalid suite");
    }

    private static void verify(Path suite, Map<String, byte[]> expected) throws IOException {
        Path output = suite.resolveSibling("benchmark.zip");
        try (OutputStream out = Files.newOutputStream(output)) {
            BenchmarkArchive.write(suite.toFile(), out);
        }
        try (ZipFile zip = new ZipFile(output.toFile())) {
            check(zip.size() == expected.size());
            for (Map.Entry<String, byte[]> item : expected.entrySet()) {
                ZipEntry entry = zip.getEntry(item.getKey());
                byte[] data = item.getValue();
                CRC32 crc = new CRC32();
                crc.update(data);
                check(entry != null && entry.getCrc() == crc.getValue() && entry.getSize() == data.length);
                check(Arrays.equals(data, zip.getInputStream(entry).readAllBytes()));
            }
        }
    }

    public static void main(String[] args) throws Exception {
        Path root = Path.of(args[0]), suite = Files.createDirectory(root.resolve("suite"));
        Path summary = suite.resolve("summary.txt");
        Path secret = Files.writeString(root.resolve("private"), "Never export");
        reject(suite);
        Files.createSymbolicLink(summary, secret);
        reject(suite);
        Files.delete(summary);
        Files.write(summary, new byte[128 * 1024 + 1]);
        reject(suite);
        Map<String, byte[]> expected = new HashMap<>();
        expected.put("summary.txt", "3× · 60 FPS\n".getBytes(StandardCharsets.UTF_8));
        Files.write(summary, expected.get("summary.txt"));
        reject(Files.createSymbolicLink(root.resolve("alias"), suite));
        verify(suite, expected);

        ByteBuffer frames = ByteBuffer.allocate(128 + 16384 * 256).order(ByteOrder.LITTLE_ENDIAN);
        frames.put("TLSFRM15".getBytes(StandardCharsets.US_ASCII)).putInt(2).putInt(128)
                .putInt(256).putInt(16384).putLong(60).putInt(0).putInt(3).putLong(100);
        frames.putLong(128, 1).putLong(136, 4).putLong(144, 123);
        Path pass = Files.createDirectory(suite.resolve("pass0"));
        Path trace = Files.createDirectory(pass.resolve("trace15"));
        Files.write(trace.resolve("frames.bin"), frames.array());
        Files.writeString(trace.resolve("scenes.bin"), "private thumbnails");
        Files.writeString(Files.createDirectory(pass.resolve("nand")).resolve("slot"), "private save");
        Files.writeString(pass.resolve("meta.txt"), "config=base\n");
        Files.writeString(pass.resolve("events.tsv"), "12 first\n");
        expected.put("pass0/frames.bin", frames.array());
        expected.put("pass0/metadata.txt", Files.readAllBytes(pass.resolve("meta.txt")));
        expected.put("pass0/events.tsv", Files.readAllBytes(pass.resolve("events.tsv")));
        verify(suite, expected);
        ByteBuffer draws = ByteBuffer.allocate(64 + 16384 * 64).order(ByteOrder.LITTLE_ENDIAN);
        draws.put("TLSDRW47".getBytes(StandardCharsets.US_ASCII)).putInt(1).putInt(64)
                .putInt(16384).putInt(0).putLong(101);
        draws.position(64);
        draws.putLong(1).putLong(4);
        for (int value : new int[]{32, 1, 32, 1, 1, 32, 1, 159, 0, 0, 32, 0}) draws.putInt(value);
        Files.write(trace.resolve("drawcalls.bin"), draws.array());
        verify(suite, expected); // Another session.
        Files.write(trace.resolve("drawcalls.bin"), draws.putLong(24, 100).array());
        expected.put("pass0/draws.csv", ("id,gameFrame,pieces,groups,legacyCalls,actualCalls,restartGroups,"
                + "restartPieces,restartCalls,restartIndices,fallbackGroups,fallbackCalls,stripPieces,fanPieces\n"
                + "1,4,32,1,32,1,1,32,1,159,0,0,32,0\n").getBytes(StandardCharsets.US_ASCII));
        verify(suite, expected);
        try (java.nio.channels.FileChannel file = java.nio.channels.FileChannel.open(
                trace.resolve("frames.bin"), java.nio.file.StandardOpenOption.WRITE);
                java.nio.channels.FileLock lock = file.lock()) {
            Map<String, byte[]> partial = new HashMap<>(expected);
            partial.remove("pass0/frames.bin");
            partial.remove("pass0/draws.csv");
            verify(suite, partial);
        }

        Path prep = Files.createDirectories(suite.resolve("preparation/trace15")).getParent();
        Path ring = prep.resolve("trace15/frames.bin");
        Files.write(ring, frames.array());
        Path cache = Files.createDirectories(prep.resolve("gx-es-v2/sources2"));
        for (int n = 0; n < 63; ++n)
            Files.writeString(cache.resolve(String.format("%016x.src", n)), "fixture");
        Files.createSymbolicLink(cache.resolve("1111111111111111.src"), secret);
        Files.createFile(cache.resolve("2222222222222222.src"));
        Files.writeString(cache.resolve("invalid.src"), "invalid");
        check(BenchmarkArchive.preparedSources(prep.toFile()) == 0);
        Files.writeString(cache.resolve("3333333333333333.src"), "fixture");
        try (java.nio.channels.FileChannel file = java.nio.channels.FileChannel.open(
                ring, java.nio.file.StandardOpenOption.WRITE);
                java.nio.channels.FileLock lock = file.lock()) {
            check(BenchmarkArchive.preparedSources(prep.toFile()) == 0);
        }
        check(BenchmarkArchive.preparedSources(prep.toFile()) == 64);
        // A matching vertex/fragment pair, a misnamed source, symlinks,
        // driver binaries and unrelated files must not be treated alike.
        Path play = Files.createDirectory(prep.resolveSibling("normal-cache"));
        byte[] program = "vertex\0fragment".getBytes(StandardCharsets.UTF_8);
        long hash = 0xcbf29ce484222325L;
        for (byte value : program) hash = (hash ^ (value & 255L)) * 0x100000001b3L;
        String name = String.format("%016x.src", hash);
        Files.write(cache.resolve(name), program);
        Files.write(cache.resolve("0000000000000000.bin"), program);
        Files.write(cache.resolve("ffffffffffffffff.src"), program);
        check(BenchmarkArchive.retainPrepared(prep.toFile(), play.toFile()) == 1);
        Path retained = play.resolve("gx-es-v2/sources2");
        check(retained.toFile().list().length == 1 && Arrays.equals(Files.readAllBytes(retained.resolve(name)), program));
        check(BenchmarkArchive.retainPrepared(prep.toFile(), play.toFile()) == 0);
        check(Files.isRegularFile(cache.resolve(name)));
        Files.delete(retained.resolve(name));
        Files.delete(retained);
        Files.createSymbolicLink(retained, suite);
        check(BenchmarkArchive.retainPrepared(prep.toFile(), play.toFile()) == 0);
        check(!Files.exists(suite.resolve(name)));
        verify(suite, expected);
        Files.createSymbolicLink(suite.resolve("pass1"), pass);
        Path second = Files.createDirectory(suite.resolve("pass2"));
        Files.createSymbolicLink(second.resolve("events.tsv"), secret);
        Files.createSymbolicLink(second.resolve("meta.txt"), secret);
        Files.createSymbolicLink(second.resolve("trace15"), trace);
        Path third = Files.createDirectories(suite.resolve("pass3/trace15"));
        Files.createSymbolicLink(third.resolve("frames.bin"), trace.resolve("frames.bin"));
        Path fourth = Files.createDirectories(suite.resolve("pass4/trace15"));
        Files.write(fourth.resolve("frames.bin"), new byte[frames.capacity() + 1]);
        Files.write(fourth.getParent().resolve("events.tsv"), new byte[65537]);
        Path last = Files.createDirectory(suite.resolve("pass5"));
        Files.writeString(last.resolve("events.tsv"), "17 interrupted\n");
        Files.writeString(Files.createDirectory(last.resolve("trace15")).resolve("frames.bin"), "truncated");
        expected.put("pass5/events.tsv", Files.readAllBytes(last.resolve("events.tsv")));
        Files.writeString(Files.createDirectory(suite.resolve("pass6")).resolve("meta.txt"), "not a pass");
        verify(suite, expected);
        System.out.println("PASS   Benchmark ZIP allowlist, partial passes, bounds, symlinks and CRC");
    }
}
