package org.laststory.nativeport;

import java.io.DataInputStream;
import java.io.EOFException;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.nio.file.DirectoryStream;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Set;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/** Install an extracted Dolphin DDS pack in private storage, independent of the game files. */
final class TexturePack {
    static final int MAX_ENTRIES = 250000;
    private static final long MAX_FILE = 96L << 20, RESERVE = 32L << 20;
    // hdtex_open keys entries by texture and optional palette hash, independent of path.
    private static final Pattern NAME = Pattern.compile("tex1_[1-9][0-9]{0,4}x[1-9][0-9]{0,4}_(?:m_)?"
            + "([0-9a-f]{16}(?:_(?:[0-9a-f]{16}|\\$))?)_[0-9]{1,3}"
            + "(?:_mip(?:0|([1-9]|1[0-5])))?(?:_arb)?\\.dds");
    private final File live, next, previous, ready, disabled;

    TexturePack(File filesDir) {
        live = new File(filesDir, "hdtextures");
        next = new File(filesDir, "hdtextures-next");
        previous = new File(filesDir, "hdtextures-previous");
        ready = new File(live, "ready.txt");
        disabled = new File(live, "disabled");
    }

    boolean installed() { return ready.isFile(); }
    boolean enabled() { return installed() && !disabled.exists(); }

    String summary() {
        if (!installed()) return "";
        try {
            if (ready.length() <= 256)
                return new String(Files.readAllBytes(ready.toPath()), StandardCharsets.UTF_8).trim();
        } catch (IOException ignored) { }
        return "Installed";
    }

    void setEnabled(boolean enabled) throws IOException {
        if (!installed()) throw new IOException("Import an HD texture pack first.");
        if (enabled) Files.deleteIfExists(disabled.toPath());
        else disabled.createNewFile();
    }

    void recover() throws IOException {
        if (previous.exists() && !live.exists()) move(previous, live);
        clear(next);
        clear(previous);
    }

    void remove() throws IOException {
        recover();
        if (live.exists()) move(live, next);
        clear(next);
    }

    private static void move(File source, File destination) throws IOException {
        Files.move(source.toPath(), destination.toPath(), StandardCopyOption.ATOMIC_MOVE);
    }

    // Only validated basenames are stored. Stream large directories without building a file list.
    private static void clear(File root) throws IOException {
        if (Files.isSymbolicLink(root.toPath())) {
            Files.delete(root.toPath());
            return;
        }
        if (!root.exists()) return;
        try (DirectoryStream<Path> files = Files.newDirectoryStream(root.toPath())) {
            for (Path file : files) Files.delete(file);
        }
        Files.delete(root.toPath());
    }

    void install(UndubFiles.Tree tree, String rootId, UndubFiles.Progress progress) throws IOException {
        recover();
        try {
            Plan plan = new Plan(tree, progress);
            progress.update("Looking for HD textures…", -1);
            plan.scan(rootId, 0);
            Files.createDirectory(next.toPath());
            String summary = plan.write();
            Files.write(new File(next, "ready.txt").toPath(), summary.getBytes(StandardCharsets.UTF_8));
            progress.check();
            if (live.exists()) move(live, previous);
            try {
                move(next, live);
            } catch (IOException e) {
                if (previous.exists()) move(previous, live);
                throw e;
            }
            try { clear(previous); } catch (IOException ignored) { /* retry on startup */ }
        } finally {
            try { clear(next); } catch (IOException ignored) { /* retry on startup */ }
        }
    }

    private final class Plan {
        final UndubFiles.Tree tree;
        final UndubFiles.Progress progress;
        final List<UndubFiles.Entry> bases = new ArrayList<>(), mips = new ArrayList<>();
        final Set<String> directories = new HashSet<>(), written = new HashSet<>();
        final byte[] buffer = new byte[256 << 10];
        int entries, skipped, textures, processed, percent = -1;
        long total, estimated;

        Plan(UndubFiles.Tree tree, UndubFiles.Progress progress) {
            this.tree = tree;
            this.progress = progress;
        }

        void scan(String id, int depth) throws IOException {
            progress.check();
            if (id == null || depth > 32 || !directories.add(id))
                throw new IOException("Invalid texture folder. Select the extracted pack folder.");
            for (UndubFiles.Entry e : tree.list(id)) {
                progress.check();
                if (++entries > MAX_ENTRIES)
                    throw new IOException("Too many files. Select just the extracted texture pack folder.");
                if (e.id == null) throw new IOException("Invalid file in texture folder.");
                if (e.directory) {
                    scan(e.id, depth + 1);
                } else if (e.name != null && e.name.regionMatches(true, 0, "tex1_", 0, 5)) {
                    Matcher m = NAME.matcher(e.name.toLowerCase(Locale.ROOT));
                    if (e.size > MAX_FILE || !m.matches()) {
                        skipped++;
                        continue;
                    }
                    (m.group(2) == null ? bases : mips).add(e);
                    estimated += Math.max(0, e.size);
                }
            }
        }

        String write() throws IOException {
            if (estimated > next.getUsableSpace() - RESERVE) throw noSpace();
            for (UndubFiles.Entry e : bases) importFile(e);
            if (textures == 0)
                throw new IOException("No supported textures found. Select an extracted Dolphin pack "
                        + "with tex1_*.dds files up to 4096×4096. PNG packs aren't supported.");
            for (UndubFiles.Entry e : mips) importFile(e);
            return String.format(Locale.US, "%,d texture%s · %,d MiB", textures,
                    textures == 1 ? "" : "s", (total + 1048575) >> 20)
                    + (skipped == 0 ? "" : String.format(Locale.US, " · %,d skipped", skipped));
        }

        void importFile(UndubFiles.Entry e) throws IOException {
            progress.check();
            int count = bases.size() + mips.size();
            int pct = 100 * processed++ / count;
            if (percent != pct) {
                percent = pct;
                progress.update("Importing HD textures…", pct);
            }
            String name = e.name.toLowerCase(Locale.ROOT);
            Matcher m = NAME.matcher(name);
            if (!m.matches()) throw new IOException("Invalid texture name.");
            String base = m.group(1), level = m.group(2);
            String key = level == null ? base : base + "_mip" + level;
            if (written.contains(key) || (level != null && !written.contains(base))) {
                skipped++;
                return;
            }
            long bytes = copy(e, new File(next, name));
            if (bytes == 0) {
                skipped++;
                return;
            }
            written.add(key);
            total += bytes;
            if (level == null) textures++;
        }

        long copy(UndubFiles.Entry e, File target) throws IOException {
            InputStream source = tree.open(e.id);
            if (source == null) throw new IOException("Could not open a texture. Please retry.");
            try (DataInputStream in = new DataInputStream(source)) {
                int header;
                try {
                    in.readFully(buffer, 0, 128);
                    header = buffer[84] == 'D' && buffer[85] == 'X' && buffer[86] == '1'
                            && buffer[87] == '0' ? 148 : 128;
                    if (header == 148) in.readFully(buffer, 128, 20);
                } catch (EOFException truncated) {
                    return 0;
                }
                long required = ddsBytes(buffer, header);
                if (required == 0 || required > MAX_FILE || (e.size > 0 && e.size < required)) return 0;
                long available = next.getUsableSpace() - RESERVE;
                if (available < Math.max(required, e.size)) throw noSpace();
                long bytes = header;
                try (FileOutputStream out = new FileOutputStream(target)) {
                    out.write(buffer, 0, header);
                    for (;;) {
                        progress.check();
                        int n = in.read(buffer);
                        if (n < 0) break;
                        bytes += n;
                        if (bytes > MAX_FILE) break;
                        if (bytes > available) throw noSpace();
                        out.write(buffer, 0, n);
                    }
                }
                if (e.size > 0 && e.size != bytes)
                    throw new IOException("The texture pack changed during import. Please retry.");
                if (bytes > MAX_FILE || bytes < required) {
                    Files.delete(target.toPath());
                    return 0;
                }
                return bytes;
            }
        }

        IOException noSpace() {
            return new IOException("Not enough free space to copy the HD texture pack.");
        }
    }

    // Match hdtex.cpp read_dds, checking the full payload before exposing a file to the renderer.
    private static long ddsBytes(byte[] data, int header) {
        ByteBuffer b = ByteBuffer.wrap(data).order(ByteOrder.LITTLE_ENDIAN);
        int w = b.getInt(16), h = b.getInt(12), levels = b.getInt(28);
        if (b.getInt(0) != 0x20534444 || b.getInt(4) != 124 || b.getInt(76) != 32
                || w < 1 || h < 1 || w > 4096 || h > 4096 || b.getInt(112) != 0
                || levels < 0 || levels > 32 - Integer.numberOfLeadingZeros(Math.max(w, h))) return 0;
        int block;
        switch (b.getInt(84)) {
            case 0x31545844: block = 8; break;  // DXT1
            case 0x33545844:                   // DXT3
            case 0x35545844: block = 16; break; // DXT5
            case 0x30315844:                   // DX10
                if (b.getInt(132) != 3 || b.getInt(140) != 1 || (b.getInt(136) & 4) != 0) return 0;
                switch (b.getInt(128)) {
                    case 71: case 72: block = 8; break;
                    case 74: case 75: case 77: case 78: case 98: case 99: block = 16; break;
                    case 28: case 29: case 87: case 91: block = 0; break;
                    default: return 0;
                }
                break;
            default:
                if ((b.getInt(80) & 0x40) == 0 || b.getInt(88) != 32 || b.getInt(96) != 0xff00)
                    return 0;
                block = 0;
        }
        long bytes = header;
        do {
            bytes += block == 0 ? w * h * 4 : ((w + 3) / 4) * ((h + 3) / 4) * block;
            w = Math.max(1, w >> 1);
            h = Math.max(1, h >> 1);
        } while (--levels > 0);
        return bytes;
    }
}
