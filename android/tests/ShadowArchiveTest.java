package org.laststory.nativeport;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.IOException;
import java.io.OutputStream;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.channels.FileChannel;
import java.nio.channels.FileLock;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardOpenOption;
import java.util.Arrays;
import java.util.zip.ZipFile;

/** Run without arguments to test, or --pack /path/to/shadow492.bin /path/to/out.zip. */
public final class ShadowArchiveTest {
    private static final int SLOTS = 48, STRIDE = 131072, SIZE = 64 + SLOTS * STRIDE;
    private static final long SESSION = 0x923456789abcdef0L;

    private static void check(boolean ok) {
        if (!ok) throw new AssertionError();
    }

    private static ByteBuffer ring(long written) {
        ByteBuffer b = ByteBuffer.allocate(SIZE).order(ByteOrder.LITTLE_ENDIAN);
        b.put("TLSH492\0".getBytes(StandardCharsets.US_ASCII)).putInt(1)
                .putInt(SLOTS).putInt(STRIDE).putInt(0).putLong(SESSION).putLong(written).putLong(13);
        for (long seq = Math.max(1, written - SLOTS + 1); seq <= written; seq++) {
            int at = 64 + (int)((seq - 1) % SLOTS) * STRIDE;
            b.position(at);
            b.putLong(seq).putInt(32).putInt(-1).putLong(seq + 39).putLong(7);
        }
        return b;
    }

    private static void reject(File root, long session) throws IOException {
        ByteArrayOutputStream out = new ByteArrayOutputStream();
        try { ShadowArchive.write(root, out, session); }
        catch (IOException expected) { check(out.size() == 0); return; }
        throw new AssertionError("Invalid capture exported");
    }

    private static void pack(Path input, Path output) throws IOException {
        check(input.getFileName().toString().equals("shadow492.bin"));
        File root = input.toAbsolutePath().getParent().toFile();
        ShadowArchive replay = ShadowArchive.inspect(root);
        try (OutputStream out = Files.newOutputStream(output, StandardOpenOption.CREATE_NEW)) {
            ShadowArchive.write(root, out, replay.session);
        }
        try (ZipFile zip = new ZipFile(output.toFile())) {
            check(zip.size() == 1 && zip.getEntry("shadow.bin").getSize() == SIZE);
            check(Arrays.equals(Files.readAllBytes(input),
                    zip.getInputStream(zip.getEntry("shadow.bin")).readAllBytes()));
        }
        System.out.println("Verified shadow.bin, " + replay.updates + " updates");
    }

    private static void valid(Path file, ByteBuffer ring, int count) throws IOException {
        Files.write(file, ring.array());
        ShadowArchive replay = ShadowArchive.inspect(file.getParent().toFile());
        check(replay.session == SESSION && replay.updates == count);
        Path zip = file.resolveSibling("test.zip");
        pack(file, zip);
        Files.delete(zip);
    }

    private static void tests(Path dir) throws Exception {
        Path file = dir.resolve("shadow492.bin");
        File root = dir.toFile();
        reject(root, SESSION);
        Files.write(file, ring(0).array());
        reject(root, SESSION);
        valid(file, ring(1).putInt(72, STRIDE).put(63 + STRIDE, (byte)91), 1);
        reject(root, 0);
        reject(root, SESSION + 1);
        valid(file, ring(51), 48);
        // A crash can happen either before or after publishing a new slot.
        valid(file, ring(48).putLong(64, 0).putInt(72, -1), 47);
        valid(file, ring(49).putLong(32, 48), 48);
        valid(file, ring(1).putLong(32, 0), 1);
        for (int i : new int[]{0, 7, 8, 12, 16, 20, 48, 63}) {
            ByteBuffer b = ring(1);
            Files.write(file, b.put(i, (byte)(b.get(i) ^ 1)).array());
            reject(root, SESSION);
        }
        for (int used : new int[]{-1, 0, 15, STRIDE + 1}) {
            Files.write(file, ring(1).putInt(72, used).array());
            reject(root, SESSION);
        }
        Files.write(file, ring(1).putLong(24, 0).array());
        reject(root, SESSION);
        Files.write(file, ring(2).putLong(64, 2).array());
        reject(root, SESSION);
        Files.write(file, ring(1).putLong(64, 49).array());
        reject(root, SESSION);
        Files.write(file, ring(49).putLong(64, 1).array());
        reject(root, SESSION);
        Files.write(file, new byte[SIZE - 1]);
        reject(root, SESSION);
        Files.write(file, new byte[SIZE + 1]);
        reject(root, SESSION);
        Files.write(file, ring(3).array());
        // A separate process models the renderer's exclusive POSIX lock.
        try (FileChannel channel = FileChannel.open(file, StandardOpenOption.WRITE);
             FileLock held = channel.lock()) {
            String java = new File(System.getProperty("java.home"), "bin/java").getPath();
            int code = new ProcessBuilder(java, "-cp", System.getProperty("java.class.path"),
                    ShadowArchiveTest.class.getName(), "--busy", dir.toString()).inheritIO().start().waitFor();
            check(code == 0);
        }
        check(ShadowArchive.inspect(root).updates == 3);
    }

    public static void main(String[] args) throws Exception {
        if (args.length == 3 && "--pack".equals(args[0])) {
            pack(new File(args[1]).toPath(), new File(args[2]).toPath());
            return;
        }
        if (args.length == 2 && "--busy".equals(args[0])) {
            reject(new File(args[1]), SESSION);
            return;
        }
        check(args.length == 0);
        Path dir = Files.createTempDirectory("shadow-archive-test");
        try { tests(dir); }
        finally {
            Files.deleteIfExists(dir.resolve("test.zip"));
            Files.deleteIfExists(dir.resolve("shadow492.bin"));
            Files.delete(dir);
        }
        System.out.println("PASS shadow replay ZIP, ring bounds, interrupted writes, session and file lock");
    }
}
