package org.laststory.nativeport;

import java.io.ByteArrayInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.Paths;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

public final class TexturePackTest {
    private static final String BASE = "tex1_8x8_m_1234567890abcdef_$_9";
    private static final String PALETTE = "tex1_8x8_1234567890abcdef_deadbeefbaddcafe_8.dds";
    private static final String PLAIN = "tex1_8x8_1234567890abcdef_6.dds";

    static void check(boolean ok) {
        if (!ok) throw new AssertionError();
    }

    interface Operation { void run() throws IOException; }

    static void fails(String reason, Operation op) throws IOException {
        try {
            op.run();
            throw new AssertionError("Expected failure: " + reason);
        } catch (IOException e) {
            if (!e.getMessage().contains(reason)) throw e;
        }
    }

    static final class Folder implements UndubFiles.Tree, UndubFiles.Progress {
        final List<UndubFiles.Entry> root = new ArrayList<>(), nested = new ArrayList<>();
        final Map<String, byte[]> files = new HashMap<>();
        int percent = -1, opened;
        boolean cancel;

        Folder() { root.add(new UndubFiles.Entry("sub", "Characters", true, -1)); }

        void add(String name, byte[] bytes) { add(name, bytes, bytes.length); }

        void add(String name, byte[] bytes, long size) {
            String id = Integer.toString(files.size());
            files.put(id, bytes);
            nested.add(new UndubFiles.Entry(id, name, false, size));
        }

        @Override public List<UndubFiles.Entry> list(String id) {
            return id.equals("root") ? root : nested;
        }

        @Override public InputStream open(String id) throws IOException {
            opened++;
            byte[] bytes = files.get(id);
            if (bytes == null) throw new IOException("Provider error");
            return new ByteArrayInputStream(bytes);
        }

        @Override public void update(String text, int pct) {
            TexturePackTest.check(pct == -1 || (pct >= percent && pct <= 100));
            percent = pct;
        }

        @Override public void check() throws IOException {
            if (cancel && opened > 0) throw new IOException("Cancelled");
        }

        void install(TexturePack pack) throws IOException { pack.install(this, "root", this); }
    }

    // 2D DDS with an optional DX10 header. Pixel data can be zero for the importer.
    static byte[] dds(int size, int fourCC, int dxgi, int levels, int bytes) {
        int header = dxgi == 0 ? 128 : 148;
        ByteBuffer b = ByteBuffer.allocate(header + bytes).order(ByteOrder.LITTLE_ENDIAN);
        b.putInt(0, 0x20534444).putInt(4, 124).putInt(12, size).putInt(16, size).putInt(28, levels);
        b.putInt(76, 32).putInt(80, fourCC == 0 ? 0x41 : 4).putInt(84, fourCC);
        if (dxgi != 0) b.putInt(128, dxgi).putInt(132, 3).putInt(140, 1);
        if (fourCC == 0) b.putInt(88, 32).putInt(92, 0xff0000).putInt(96, 0xff00);
        return b.array();
    }

    public static void main(String[] args) throws IOException {
        Path dir = Paths.get(args[0]), live = dir.resolve("hdtextures");
        Path next = dir.resolve("hdtextures-next"), previous = dir.resolve("hdtextures-previous");
        TexturePack pack = new TexturePack(dir.toFile());
        check(!pack.installed() && !pack.enabled() && pack.summary().isEmpty());
        fails("Import", () -> pack.setEnabled(true));

        byte[] main = dds(8, 0x31545844, 0, 1, 32);
        byte[] mip = dds(4, 0x31545844, 0, 1, 8);
        Folder good = new Folder();
        good.add(BASE + "_mip1_arb.dds", mip);  // Mip may be listed before its base.
        good.add(BASE + "_arb.DDS", main, -1);
        good.add(PALETTE, dds(8, 0x30315844, 98, 2, 80));
        good.add(PLAIN, dds(8, 0, 0, 1, 256));
        good.add(BASE + ".dds", mip);  // Same native key. The first valid entry wins.
        good.add("readme.txt", null, -1);
        good.add("tex1_../../escape.dds", null, -1);
        good.add("tex1_8x8_0123456789abcdef_6_mip1.dds", mip);
        good.add("tex1_8x8_0123456789abcdef_6.png", null, -1);
        good.add("tex1_8x8_0123456789abcdef_6.dds", null, (96L << 20) + 1);
        byte[] tooWide = dds(4097, 0x31545844, 0, 1, 8200);
        ByteBuffer.wrap(tooWide).order(ByteOrder.LITTLE_ENDIAN).putInt(12, 1);
        good.add("tex1_8x8_1123456789abcdef_6.dds", tooWide);
        good.add("tex1_8x8_2123456789abcdef_6.dds", dds(8, 0x30315844, 85, 1, 64));
        good.add("tex1_8x8_3123456789abcdef_6.dds", dds(8, 0x33545844, 0, 2, 64), -1);
        good.add("tex1_8x8_4123456789abcdef_6.dds", new byte[100]);
        good.install(pack);
        check(pack.installed() && pack.enabled() && good.percent > 0);
        check(pack.summary().equals("3 textures · 1 MiB · 9 skipped"));
        check(Arrays.equals(main, Files.readAllBytes(live.resolve(BASE + "_arb.dds"))));
        check(Arrays.equals(mip, Files.readAllBytes(live.resolve(BASE + "_mip1_arb.dds"))));
        check(live.toFile().list().length == 5 && !Files.exists(dir.resolve("escape.dds")));
        pack.setEnabled(false);
        check(pack.installed() && !new TexturePack(dir.toFile()).enabled());

        Folder png = new Folder();
        png.add(BASE + ".png", null, -1);
        fails("PNG", () -> png.install(pack));
        Folder cycle = new Folder();
        cycle.nested.add(new UndubFiles.Entry("root", "back", true, -1));
        fails("Invalid", () -> cycle.install(pack));
        Folder changed = new Folder();
        changed.add(PLAIN, main, main.length + 8);
        fails("changed", () -> changed.install(pack));
        Folder replacement = new Folder();
        replacement.add(PLAIN, dds(512, 0x35545844, 0, 1, 262144));
        replacement.cancel = true;
        fails("Cancelled", () -> replacement.install(pack));
        replacement.cancel = false;
        replacement.add(PALETTE, null, -1);
        fails("Provider", () -> replacement.install(pack));
        check(!Files.exists(next) && !pack.enabled() && Files.exists(live.resolve(PALETTE)));

        // Killed between renames, then after commit with the old copy still present.
        Files.move(live, previous);
        Files.createDirectory(next);
        Files.write(next.resolve("partial.dds"), main);
        pack.recover();
        check(pack.installed() && !pack.enabled() && !Files.exists(next) && !Files.exists(previous));
        pack.setEnabled(true);
        check(pack.enabled());
        replacement.nested.remove(1);
        replacement.install(pack);
        check(pack.summary().equals("1 texture · 1 MiB") && !Files.exists(live.resolve(PALETTE)));
        check(Files.size(live.resolve(PLAIN)) == 262272);
        Files.createDirectory(previous);
        pack.recover();
        check(!Files.exists(previous) && pack.enabled());
        Folder edge = new Folder();
        byte[] wide = dds(4096, 0x33545844, 0, 0, 16384);
        ByteBuffer.wrap(wide).order(ByteOrder.LITTLE_ENDIAN).putInt(12, 1);
        edge.add(BASE + "_mip0.dds", wide);
        edge.install(pack);
        check(Files.exists(live.resolve(BASE + "_mip0.dds")));
        pack.remove();
        check(!pack.installed() && !Files.exists(live) && !Files.exists(next));
    }
}
