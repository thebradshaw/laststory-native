package org.laststory.nativeport;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.io.RandomAccessFile;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.Arrays;
import java.util.HashMap;
import java.util.Map;
import java.util.zip.ZipEntry;
import java.util.zip.ZipFile;

public final class TraceArchiveTest {
    private static final long SESSION = 0x90123456abcdef11L;
    private static File root;
    private static Path frames, scenes, motion, weapon, draws;
    private static ByteBuffer timing, images;

    private static void check(boolean valid) {
        if (!valid) throw new AssertionError();
    }

    private interface Action { void run() throws Exception; }

    private static void fails(Action action) throws Exception {
        try { action.run(); }
        catch (IOException expected) { return; }
        throw new AssertionError("Invalid trace accepted");
    }

    private static void reject(long id, boolean include) throws Exception {
        ByteArrayOutputStream out = new ByteArrayOutputStream();
        fails(() -> TraceArchive.write(root, out, id, include, "0.15", "Phone", 37));
        check(out.size() == 0);
    }

    private static void verifyZip(boolean include) throws Exception {
        verifyZip(include, null);
    }

    private static void verifyZip(boolean include, byte[] motionData) throws Exception {
        verifyZip(include, motionData, null);
    }

    private static void verifyZip(boolean include, byte[] motionData, String csv) throws Exception {
        check(TraceArchive.inspect(root).motion == (motionData != null));
        Path output = root.toPath().resolve(include ? "both.zip" : "timing.zip");
        try (java.io.OutputStream out = Files.newOutputStream(output)) {
            TraceArchive.write(root, out, SESSION, include, "0.15", "Phone\nModel", 37);
        }
        Map<String, byte[]> expected = new HashMap<>();
        expected.put("metadata.txt", ("version=0.15\nmodel=Phone Model\napi=37\nthumbnails="
                + include + "\n").getBytes(StandardCharsets.UTF_8));
        expected.put("frames.bin", timing.array());
        if (motionData != null) expected.put("motion.bin", motionData);
        if (csv != null) expected.put("draws.csv", csv.getBytes(StandardCharsets.US_ASCII));
        if (include) expected.put("scenes.bin", images.array());
        try (ZipFile zip = new ZipFile(output.toFile())) {
            check(zip.size() == expected.size());
            for (String key : expected.keySet()) {
                ZipEntry entry = zip.getEntry(key);
                check(entry != null && Arrays.equals(expected.get(key), zip.getInputStream(entry).readAllBytes()));
            }
        }
    }

    private static void testDraws() throws Exception {
        ByteBuffer data = ByteBuffer.allocate(64 + 16384 * 64).order(ByteOrder.LITTLE_ENDIAN);
        data.put("TLSDRW47".getBytes(StandardCharsets.US_ASCII)).putInt(1).putInt(64)
                .putInt(16384).putInt(0).putLong(SESSION);
        // The capture has wrapped by one slot. Stale, incomplete, mismatched
        // and out-of-window records must not accompany valid timing rows.
        long last = timing.getLong(24);
        timing.putLong(24, 16385);
        for (int id : new int[]{2, 3, 4, 5, 16384, 16385, 16390}) {
            int slot = (id - 1) % 16384;
            timing.position(128 + 256 * slot);
            timing.putLong(id).putLong(id / 2).putLong(id == 5 ? 0 : 123);
            data.position(64 + 64 * slot);
            data.putLong(id == 3 ? 0 : id).putLong(id == 4 ? 1 : id / 2);
            for (int value : new int[]{64, 3, 50, 4, 2, 48, 2, -1, 1, 2, 46, 2}) data.putInt(value);
        }
        String header = "id,gameFrame,pieces,groups,legacyCalls,actualCalls,restartGroups,restartPieces,"
                + "restartCalls,restartIndices,fallbackGroups,fallbackCalls,stripPieces,fanPieces\n";
        String counts = ",64,3,50,4,2,48,2,4294967295,1,2,46,2\n";
        String csv = header + "2,1" + counts + "16384,8192" + counts + "16385,8192" + counts;
        Files.write(frames, timing.array());
        Files.write(draws, data.array());
        verifyZip(false, null, csv);
        verifyZip(true, null, csv);
        for (int[] bad : new int[][]{{0, 0}, {8, 2}, {12, 256}, {16, 1}, {24, 0}}) {
            int offset = bad[0], saved = data.getInt(offset);
            Files.write(draws, data.putInt(offset, bad[1]).array());
            verifyZip(false);
            data.putInt(offset, saved);
        }
        Files.write(draws, Arrays.copyOf(data.array(), data.capacity() - 1));
        verifyZip(false);
        Files.write(draws, Arrays.copyOf(data.array(), data.capacity() + 1));
        verifyZip(false);
        Files.delete(draws);
        Files.createSymbolicLink(draws, Files.write(root.toPath().resolve("other-draws.bin"), data.array()));
        verifyZip(false);
        Files.delete(draws);
        Files.write(frames, timing.putLong(24, last).array());
    }

    private static byte[] testMotion() throws Exception {
        ByteBuffer samples = ByteBuffer.allocate(64 + 256 * 512).order(ByteOrder.LITTLE_ENDIAN);
        samples.put("TLSMOT38".getBytes(StandardCharsets.US_ASCII)).putInt(1).putInt(512)
                .putInt(256).putInt(0).putLong(SESSION).putInt(256);
        samples.putInt(samples.capacity() - 4, 0x12345678);
        byte[] data = samples.array();
        Files.write(motion, data);
        verifyZip(false, data);
        for (int[] bad : new int[][]{{0,0}, {8,2}, {12,256}, {16,128}, {24,0}, {32,-1}, {32,257}}) {
            int offset = bad[0], saved = samples.getInt(offset);
            Files.write(motion, samples.putInt(offset, bad[1]).array());
            verifyZip(false);  // Reject malformed or stale motion without losing timings.
            samples.putInt(offset, saved);
        }
        Files.write(motion, Arrays.copyOf(data, data.length - 1));
        verifyZip(false);
        Files.write(motion, Arrays.copyOf(data, data.length + 1));
        verifyZip(false);
        Files.delete(motion);
        Path target = Files.write(root.toPath().resolve("other-motion.bin"), data);
        Files.createSymbolicLink(motion, target);
        verifyZip(false);
        Files.delete(motion);
        Files.write(motion, samples.putInt(32, 0).array());
        verifyZip(false, data);
        Files.write(motion, samples.putInt(32, 2).array());
        return data;
    }

    private static void weaponZip(boolean withImages, int count) throws Exception {
        TraceArchive preview = TraceArchive.inspect(root);
        check(preview.weaponFrames == count);
        Path file = root.toPath().resolve("weapon.zip");
        try (java.io.OutputStream out = Files.newOutputStream(file)) {
            TraceArchive exported = TraceArchive.write(root, out, SESSION, withImages, "0.42", "Phone", 37);
            check(exported.weaponFrames == count);
        }
        try (ZipFile zip = new ZipFile(file.toFile())) {
            check(zip.getEntry("frames.bin") != null && zip.getEntry("motion.bin") != null);
            check((zip.getEntry("scenes.bin") != null) == withImages);
            ZipEntry poses = zip.getEntry("weapon.bin");
            check((poses != null) == (count > 0));
            if (poses != null) {
                check(poses.getSize() == Files.size(weapon));
                try (InputStream a = Files.newInputStream(weapon); InputStream b = zip.getInputStream(poses)) {
                    byte[] left = new byte[65536], right = new byte[left.length];
                    for (;;) {
                        int n = a.readNBytes(left, 0, left.length);
                        check(n == b.readNBytes(right, 0, right.length));
                        if (n == 0) break;
                        check(Arrays.equals(left, 0, n, right, 0, n));
                    }
                }
            }
        }
    }

    private static void testWeapon(byte[] motionData) throws Exception {
        int saved = timing.getInt(32);
        int options = TraceArchive.recordingOptions(3 | 64 | 128 | 512 | (1 << 19), true);
        check(options == (7 | TraceArchive.ROLLING | TraceArchive.THUMBNAILS | TraceArchive.WEAPON));
        check(TraceArchive.recordingOptions(options | (1 << 19), false) ==
                (7 | TraceArchive.ROLLING | TraceArchive.THUMBNAILS | (1 << 19)));
        Files.write(motion, motionData);
        ByteBuffer h = ByteBuffer.allocate(64).order(ByteOrder.LITTLE_ENDIAN);
        h.put("TLSWPN40".getBytes(StandardCharsets.US_ASCII)).putInt(1).putInt(524288)
                .putInt(120).putInt(0).putLong(SESSION).putLong(6);
        int size = 64 + 120 * 524288;
        try (RandomAccessFile f = new RandomAccessFile(weapon.toFile(), "rw")) {
            f.write(h.array());
            f.seek(size - 4);
            f.writeInt(0x98765432);
            // A valid file alone cannot opt an ordinary session into sharing.
            check(!TraceArchive.inspect(root).weaponRequested);
            weaponZip(false, 0);
            Files.write(frames, timing.putInt(32, options).array());
            check(TraceArchive.inspect(root).weaponRequested);
            weaponZip(true, 6);
            f.seek(0);
            f.write(h.putLong(32, 150).array());
            weaponZip(false, 120);
            for (int[] bad : new int[][]{{0,0}, {8,2}, {12,0}, {16,240}, {32,0}, {24,0}}) {
                int offset = bad[0], value = h.getInt(offset);
                f.seek(0);
                f.write(h.putInt(offset, bad[1]).array());
                check(TraceArchive.inspect(root).weaponFrames == 0);
                h.putInt(offset, value);
            }
            weaponZip(false, 0); // Stale poses must not prevent timing export.
            f.seek(0);
            f.write(h.array());
            f.setLength(size - 1);
            check(TraceArchive.inspect(root).weaponFrames == 0);
            f.setLength(size + 1);
            check(TraceArchive.inspect(root).weaponFrames == 0);
            f.setLength(size);
        }
        Path target = Files.move(weapon, root.toPath().resolve("other-weapon.bin"));
        Files.createSymbolicLink(weapon, target);
        weaponZip(false, 0);
        Files.delete(weapon);
        Files.delete(motion);
        Files.write(frames, timing.putInt(32, saved).array());
    }

    public static void main(String[] args) throws Exception {
        root = new File(args[0]);
        Path directory = root.toPath().resolve("trace15");
        frames = directory.resolve("frames.bin");
        scenes = directory.resolve("scenes.bin");
        motion = directory.resolve("motion.bin");
        weapon = directory.resolve("weapon.bin");
        draws = directory.resolve("drawcalls.bin");
        if (args.length > 1) {
            // Python holds an exclusive fcntl lock like the SDL process.
            fails(() -> TraceArchive.inspect(root));
            reject(SESSION, false);
            fails(() -> TraceArchive.clearPrevious(root));
            check(Files.exists(frames) && Files.exists(scenes) && Files.exists(motion) && Files.exists(weapon));
            check(Files.exists(draws));
            System.out.println("PASS   Refuse live export and deletion");
            return;
        }
        Files.createDirectory(directory);
        Path other = Files.writeString(directory.resolve("save.bin"), "Never export");
        timing = ByteBuffer.allocate(128 + 16384 * 256).order(ByteOrder.LITTLE_ENDIAN);
        timing.put("TLSFRM15".getBytes(StandardCharsets.US_ASCII)).putInt(1).putInt(128)
                .putInt(256).putInt(16384).putLong(0).putInt(1024 + 7).putInt(12).putLong(SESSION);
        images = ByteBuffer.allocate(64 + 200 * 57632).order(ByteOrder.LITTLE_ENDIAN);
        images.put("TLSSC015".getBytes(StandardCharsets.US_ASCII)).putInt(1).putInt(160).putInt(90)
                .putInt(4).putInt(200).putInt(57632).putLong(SESSION);
        Files.write(frames, timing.array());
        fails(() -> TraceArchive.inspect(root)); // No records
        Files.write(frames, timing.putLong(24, 1).array());
        Files.write(frames, timing.putInt(8, 3).array());
        reject(SESSION, false);
        Files.write(frames, timing.putInt(8, 2).array());
        verifyZip(false);
        Files.write(frames, timing.putInt(32, 7).array()); // Ordinary Play, no thumbnails.
        byte[] data = testMotion();
        Files.delete(motion);
        Files.write(frames, timing.putInt(8, 1).putInt(32, 7 | TraceArchive.THUMBNAILS).array());
        TraceArchive one = TraceArchive.inspect(root);
        check(one.pictures == 1 && !one.thumbnails && one.session == SESSION);
        verifyZip(false);
        Files.write(scenes, images.array());
        check(!TraceArchive.inspect(root).thumbnails); // Allocated but empty
        Files.write(scenes, images.putLong(64, 1).array());
        Files.write(frames, timing.putLong(24, 18000).array());
        TraceArchive full = TraceArchive.inspect(root);
        check(full.pictures == 16384 && full.thumbnails);
        testDraws();
        verifyZip(true);
        verifyZip(false);
        Files.write(motion, data);
        verifyZip(true, data);
        verifyZip(false, data);
        Files.delete(motion);
        reject(SESSION - 1, true); // A different run since choosing the destination
        Files.write(scenes, images.putLong(32, SESSION - 1).array());
        check(!TraceArchive.inspect(root).thumbnails);
        reject(SESSION, true);
        Files.write(scenes, images.putLong(32, SESSION).putLong(64, 0).putLong(64 + 57632, 2).array());
        check(TraceArchive.inspect(root).thumbnails);
        Files.write(frames, timing.putInt(32, 7 | TraceArchive.THUMBNAILS | TraceArchive.ROLLING).array());
        verifyZip(true);  // A pre-0.36 rolling capture still exports.
        images = ByteBuffer.allocate(64 + 200 * 230432).order(ByteOrder.LITTLE_ENDIAN);
        images.put("TLSSC015".getBytes(StandardCharsets.US_ASCII)).putInt(1).putInt(320).putInt(180)
                .putInt(4).putInt(200).putInt(230432).putLong(SESSION);
        Files.write(scenes, images.putLong(64+230432, 2).putInt(images.capacity()-4, 0x76543210).array());
        check(TraceArchive.inspect(root).thumbnails);
        testWeapon(data);
        verifyZip(true);
        verifyZip(false);
        Files.write(frames, timing.putInt(32, 7 | TraceArchive.THUMBNAILS).array());
        reject(SESSION, true);  // Sparse capture must remain 160 × 90.
        Files.write(frames, timing.putInt(32, 7 | TraceArchive.THUMBNAILS | TraceArchive.ROLLING).array());
        Files.write(scenes, images.putInt(28, 57632).array());
        reject(SESSION, true);  // Mismatched stride.
        Files.write(scenes, images.putInt(28, 230432).putInt(12, 640).putInt(16, 90).array());
        reject(SESSION, true);  // Same area, unsupported dimensions.
        images.putInt(12, 320).putInt(16, 180);
        Files.write(frames, timing.putInt(32, 7).array());
        reject(SESSION, true); // Capture was disabled even though a file exists
        Files.write(frames, timing.putInt(32, 7 | 512).array());
        reject(SESSION, false);
        Files.write(frames, timing.putInt(32, 7 | TraceArchive.THUMBNAILS | TraceArchive.ROLLING).putInt(16, 64).array());
        reject(SESSION, false);
        Files.write(frames, new byte[129]);
        reject(SESSION, false);
        Files.write(motion, data);
        Files.write(weapon, new byte[1]);
        Files.write(draws, new byte[1]);
        TraceArchive.clearPrevious(root);
        check(Files.exists(other) && !Files.exists(frames) && !Files.exists(scenes) && !Files.exists(motion));
        check(!Files.exists(weapon) && !Files.exists(draws));
        Files.write(motion, data);
        Files.write(weapon, new byte[1]);
        Files.write(draws, new byte[1]);
        TraceArchive.clearPrevious(root);
        check(!Files.exists(weapon) && !Files.exists(draws));
        check(Files.exists(other) && !Files.exists(motion)); // Orphaned file after a failed launch.
        Files.createSymbolicLink(frames, Files.write(root.toPath().resolve("elsewhere"), timing.putInt(16,256).array()));
        reject(SESSION, false);
        Files.delete(frames);
        Files.write(frames, timing.array());
        Files.createSymbolicLink(scenes, Files.write(root.toPath().resolve("private"), images.array()));
        reject(SESSION, true);
        Files.delete(scenes);
        Files.write(scenes, images.array());
        Files.write(motion, data);
        Files.write(weapon, new byte[1]);
        Files.write(draws, new byte[1]);
        System.out.println("PASS   Timings, draw counts, motion, weapon poses, visual ZIP, bounds, opt-in, session, symlinks, short runs and wraparound");
    }
}
