package org.laststory.nativeport;

import java.io.ByteArrayInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.Paths;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.stream.Stream;
import java.util.zip.Adler32;

/** Host test. All base files, patches and replacements are synthetic. */
public final class UndubFilesTest {
    private static void expect(boolean ok, String detail) {
        if (!ok) throw new AssertionError(detail);
    }

    private interface Action { void run() throws IOException; }

    private static void reject(String detail, Action action) {
        try { action.run(); }
        catch (IOException expected) { return; }
        throw new AssertionError("Accepted " + detail);
    }

    private static byte[] ascii(String text) {
        return text.getBytes(StandardCharsets.US_ASCII);
    }

    // A single VCD_SOURCE + VCD_ADLER32 window. COPY the entire small base
    // from address zero and ADD three bytes. All lengths fit one VCD integer byte.
    private static byte[] delta(byte[] base) {
        expect(base.length < 120, "test fixture too long");
        Adler32 checksum = new Adler32();
        checksum.update(base);
        checksum.update(ascii("raw"));
        return ByteBuffer.allocate(25)
                .putInt(0xd6c3c400).put((byte) 0)
                .put((byte) 5).put((byte) base.length).put((byte) 0)
                .put((byte) 16).put((byte) (base.length + 3))
                .put(new byte[]{0, 3, 3, 1}).putInt((int) checksum.getValue())
                .put(ascii("raw")).put(new byte[]{19, (byte) base.length, 4, 0}).array();
    }

    // The provider exposes only directory listings and input streams, never paths.
    private static final class Source implements UndubFiles.Tree, UndubFiles.Progress {
        final Map<String, byte[]> files = new LinkedHashMap<>();
        int opened, cancelAt = Integer.MAX_VALUE;
        boolean cancelled;

        @Override public List<UndubFiles.Entry> list(String id) {
            Map<String, UndubFiles.Entry> children = new LinkedHashMap<>();
            for (Map.Entry<String, byte[]> entry : files.entrySet()) {
                if (!entry.getKey().startsWith(id)) continue;
                String relative = entry.getKey().substring(id.length());
                int split = relative.indexOf('/');
                String name = split < 0 ? relative : relative.substring(0, split);
                String child = id + name + (split < 0 ? "" : "/");
                children.put(child, new UndubFiles.Entry(child, name, split >= 0,
                        split < 0 ? entry.getValue().length : 0));
            }
            return new ArrayList<>(children.values());
        }

        @Override public InputStream open(String id) {
            expect(files.containsKey(id), "Unexpected document " + id);
            opened++;
            return new ByteArrayInputStream(files.get(id));
        }

        @Override public void update(String message, int percent) {
            expect(percent >= -1 && percent <= 100, "Progress outside range");
        }

        @Override public void check() throws IOException {
            if (opened >= cancelAt) {
                cancelled = true;
                throw new IOException("User cancelled");
            }
        }

        void install(UndubFiles importer) throws IOException {
            importer.install(this, "", this);
        }
    }

    private static final String SOUND = "sound/lastworld.brsar";
    private static final Map<String, byte[]> BASE = new LinkedHashMap<>();
    static {
        BASE.put(SOUND, ascii("RSAR-test"));
        BASE.put("sound/stream/line.brstm", ascii("voice-test"));
        for (int i = 0; i < 18; i++)
            BASE.put("movie/scene" + i + ".thp", ascii("movie" + i));
        for (String path : new String[]{"pack/filesystem", "preload/boot"}) {
            BASE.put(path + ".pk", ascii(path + "-data"));
            BASE.put(path + ".pkh", ascii(path + "-header"));
        }
    }

    private static byte[] replacement(String key, String suffix) {
        byte[] base = BASE.get(key);
        return ByteBuffer.allocate(base.length + suffix.length()).put(base).put(ascii(suffix)).array();
    }

    private static Source fixture(boolean raw) {
        Source source = new Source();
        for (String key : BASE.keySet()) {
            String[] parts = key.split("/", 2);
            if (!raw) {
                source.files.put("files/" + key, replacement(key, "pc"));
            } else if (parts[0].equals("sound")) {
                source.files.put("data/UNDUB/files/" + key, replacement(key, "raw"));
            } else {
                String folder = "data/" + parts[0] + "_xdelta/";
                if (!parts[0].equals("movie")) folder += "NA/";
                source.files.put(folder + parts[1] + ".xdelta", delta(BASE.get(key)));
            }
        }
        // Neither a PC helper nor a patch for a different region belongs in the overlay.
        source.files.put("helper.exe", ascii("ignored"));
        if (raw) source.files.put("data/pack_xdelta/EU/filesystem.pk.xdelta", ascii("wrong region"));
        else source.files.put("files/movie/Thumbs.db", ascii("ignored"));
        return source;
    }

    private static void verify(Path root, String version, boolean enabled) throws IOException {
        UndubFiles fresh = new UndubFiles(root.toFile());
        expect(fresh.installed() == (version != null) && fresh.enabled() == enabled, "Unexpected saved state");
        expect(!Files.exists(root.resolve("undub-next")) && !Files.exists(root.resolve("undub-previous")),
                "Unfinished install");
        Path overlay = root.resolve("undub/files");
        for (String key : BASE.keySet()) {
            Path disc = root.resolve("game/files").resolve(key.toUpperCase(Locale.ROOT));
            expect(Arrays.equals(Files.readAllBytes(disc), BASE.get(key)), "Changed original " + key);
            if (version != null)
                expect(Arrays.equals(Files.readAllBytes(overlay.resolve(key)), replacement(key, version)),
                        "Wrong replacement " + key);
        }
        if (version == null) {
            expect(!Files.exists(root.resolve("undub")), "Overlay not removed");
        } else try (Stream<Path> paths = Files.walk(overlay)) {
            expect(paths.filter(Files::isRegularFile).count() == BASE.size(), "Unexpected overlay entries");
        }
    }


    // Made from these synthetic bytes with xdelta3 -e -A -S lzma -W 262144.
    // The three windows share compressed-section state, even across short reads.
    private static void compressedPatch(Path root) throws IOException {
        byte[] source = new byte[620000];
        for (int i = 0; i < source.length; i++) source[i] = (byte)(i * 13 + i / 257);
        byte[] pattern = ascii("xdelta-voice-test\n");
        ByteBuffer bytes = ByteBuffer.allocate(130000 + pattern.length * 36000);
        bytes.put(source, 370000, 30000);
        for (int i = 0; i < 36000; i++) bytes.put(pattern);
        bytes.put(source, 150000, 80000).put(source, 600000, 20000);
        byte[] delta = java.util.Base64.getDecoder().decode(
                "1sPEAAECBYKqAABikIAAAy4mA7UzuHgS/Td6WFoAAAD/EtlBAgAhAQwAAACPmEGcAQAReGRlbHRhLXZv"
                + "aWNlLXRlc3QKCv03elhaAAAA/xLZQQIAIQEMAAAAj5hBnAEACROB6jABEiOOlT6/UBIEIZCAAAEPBgGo"
                + "TzLJEsAAEQAHXQCAGso9AAAAARITj/9uAAWGgHAAMY++EAMOEgb1v0mHEoAAEQAHAKBK/HDKI6cOAgAN"
                + "ARIjibBeE4TxABOBnCASgY9wvUA=");
        Path original = Files.write(root.resolve("original"), source);
        Path target = root.resolve("target");
        Source job = new Source();
        UndubDelta.apply(original.toFile(), new ByteArrayInputStream(delta) {
            @Override public int read(byte[] b, int off, int len) {
                return super.read(b, off, Math.min(len, 7));
            }
        }, target.toFile(), job, delta.length, bytes.capacity());
        expect(Arrays.equals(bytes.array(), Files.readAllBytes(target)), "Incorrect multi-window output");
        reject("truncated stream", () -> UndubDelta.apply(original.toFile(),
                new ByteArrayInputStream(delta, 0, delta.length - 2), target.toFile(), job, -1, bytes.capacity()));
        reject("short provider read", () -> UndubDelta.apply(original.toFile(),
                new ByteArrayInputStream(delta), target.toFile(), job, delta.length + 1, bytes.capacity()));
        reject("oversize delta output", () -> UndubDelta.apply(original.toFile(),
                new ByteArrayInputStream(delta), target.toFile(), job, delta.length, bytes.capacity() - 1));
        expect(Arrays.equals(source, Files.readAllBytes(original)), "The original file changed");
    }

    public static void main(String[] args) throws IOException {
        Path root = Paths.get(args[0]);
        compressedPatch(root);
        UndubFiles importer = new UndubFiles(root.toFile());
        reject("enable before import", () -> importer.setEnabled(true));
        reject("no installed game", () -> fixture(false).install(importer));
        for (String key : BASE.keySet()) {
            Path disc = root.resolve("game/files").resolve(key.toUpperCase(Locale.ROOT));
            Files.createDirectories(disc.getParent());
            Files.write(disc, BASE.get(key));
        }
        verify(root, null, false);
        Source pc = fixture(false);
        pc.install(importer);
        expect(pc.opened == BASE.size(), "Read unrelated PC files");
        verify(root, "pc", true);
        importer.setEnabled(false);
        verify(root, "pc", false);

        // A failed replacement must preserve both the old bytes and the user's switch.
        for (String missing : new String[]{"files/movie/scene1.thp", "files/preload/boot.pkh",
                "files/pack/filesystem.pk", "files/" + SOUND}) {
            Source incomplete = fixture(false);
            incomplete.files.remove(missing);
            reject("missing " + missing, () -> incomplete.install(importer));
        }
        for (String bad : new String[]{"files/movie/SCENE1.THP", "files/movie/../outside", "files/LastWorld.sel",
                "files/" + SOUND}) {
            Source malformed = fixture(false);
            malformed.files.put(bad, ascii("bad input"));
            reject(bad, () -> malformed.install(importer));
        }
        verify(root, "pc", false);
        Source broken = fixture(true);
        broken.files.get("data/preload_xdelta/NA/boot.pk.xdelta")[14] ^= 1; // Adler-32
        reject("damaged delta", () -> broken.install(importer));
        verify(root, "pc", false);
        for (boolean patch : new boolean[]{false, true}) {
            Source cancelled = fixture(patch);
            cancelled.cancelAt = 5;
            reject("cancelled import", () -> cancelled.install(importer));
            expect(cancelled.cancelled, "Expected cancellation during install");
            verify(root, "pc", false);
        }

        // Recover from interruption between the two directory renames.
        Path previous = root.resolve("undub-previous");
        Files.move(root.resolve("undub"), previous);
        Files.write(Files.createDirectory(root.resolve("undub-next")).resolve("partial"), ascii("incomplete"));
        importer.recover();
        verify(root, "pc", false);
        importer.setEnabled(true);
        verify(root, "pc", true);

        Source raw = fixture(true);
        raw.install(importer);
        expect(raw.opened == BASE.size(), "Read unrelated patch files");
        verify(root, "raw", true);
        Files.createDirectory(previous); // Killed after committing the new overlay.
        importer.recover();
        verify(root, "raw", true);
        importer.remove();
        verify(root, null, false);
        importer.install(raw, "data/", raw);
        verify(root, "raw", true);
        System.out.println("PASS   UNDUB patch and PC imports, validation, cancellation and recovery");
    }
}
