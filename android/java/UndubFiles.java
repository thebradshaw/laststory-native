package org.laststory.nativeport;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.FileVisitResult;
import java.nio.file.Files;
import java.nio.file.LinkOption;
import java.nio.file.Path;
import java.nio.file.SimpleFileVisitor;
import java.nio.file.StandardCopyOption;
import java.nio.file.attribute.BasicFileAttributes;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Set;
import java.util.TreeMap;

/** User-supplied UNDUB v1.2 files. Only the private overlay can change. */
final class UndubFiles {
    interface Tree {
        List<Entry> list(String id) throws IOException;
        InputStream open(String id) throws IOException;
    }

    static final class Entry {
        final String id, name;
        final boolean directory;
        final long size;

        Entry(String id, String name, boolean directory, long size) {
            this.id = id;
            this.name = name;
            this.directory = directory;
            this.size = size;
        }
    }

    interface Progress {
        void update(String message, int percent);
        void check() throws IOException;
    }

    private static final long LIMIT = 4L << 30, RESERVE = 32L << 20;
    static final int MAX_ENTRIES = 65536;
    private final File game, live, next, previous;

    UndubFiles(File filesDir) {
        game = new File(filesDir, "game/files");
        live = new File(filesDir, "undub");
        next = new File(filesDir, "undub-next");
        previous = new File(filesDir, "undub-previous");
    }

    boolean installed() { return new File(live, "ready.txt").isFile(); }
    boolean enabled() { return installed() && !new File(live, "disabled").exists(); }

    void setEnabled(boolean enabled) throws IOException {
        if (!installed()) throw new IOException("Import Japanese voices first.");
        File marker = new File(live, "disabled");
        if (enabled) Files.deleteIfExists(marker.toPath());
        else marker.createNewFile();
    }

    // If the launcher was killed between the two renames, restore the old
    // overlay. Seeing both directories means the new one was committed.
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

    void install(Tree tree, String rootId, Progress progress) throws IOException {
        recover();
        try {
            Plan plan = new Plan(tree, progress);
            plan.scan(rootId);
            Files.createDirectory(next.toPath());
            plan.write();
            progress.check();
            Files.write(new File(next, "ready.txt").toPath(), "complete\n".getBytes(StandardCharsets.US_ASCII));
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

    private static void move(File source, File destination) throws IOException {
        Files.move(source.toPath(), destination.toPath(), StandardCopyOption.ATOMIC_MOVE);
    }

    private static void clear(File root) throws IOException {
        if (!root.exists()) return;
        Files.walkFileTree(root.toPath(), new SimpleFileVisitor<Path>() {
            @Override public FileVisitResult visitFile(Path file, BasicFileAttributes attributes)
                    throws IOException {
                Files.delete(file);
                return FileVisitResult.CONTINUE;
            }
            @Override public FileVisitResult postVisitDirectory(Path path, IOException error)
                    throws IOException {
                if (error != null) throw error;
                Files.delete(path);
                return FileVisitResult.CONTINUE;
            }
        });
    }

    private static final class Step {
        final Entry source;
        final File original;
        final String path;
        final boolean delta;
        Step(Entry source, File original, String path, boolean delta) {
            this.source = source;
            this.original = original;
            this.path = path;
            this.delta = delta;
        }
        long estimate() { return delta || source.size < 0 ? original.length() : source.size; }
    }

    private static IOException incomplete() {
        return new IOException("Select the extracted UNDUB v1.2 patch or a complete PC undub folder. Check sound, movie, pack and preload files.");
    }

    private final class Plan {
        private final Tree tree;
        private final Progress progress;
        private final Set<String> visited = new HashSet<>(), destinations = new HashSet<>();
        private final List<Step> steps = new ArrayList<>();
        private int entries, movies;
        private long estimated, written;

        Plan(Tree tree, Progress progress) {
            this.tree = tree;
            this.progress = progress;
        }

        // Document names are untrusted. Check each component before joining,
        // including duplicates which collapse under WiiKit's case folding.
        private Map<String, Entry> list(String id) throws IOException {
            progress.check();
            if (id == null || !visited.add(id)) throw incomplete();
            Map<String, Entry> result = new TreeMap<>();
            for (Entry e : tree.list(id)) {
                String name = e.name;
                if (++entries > MAX_ENTRIES || e.id == null || name == null || name.isEmpty()
                        || name.length() > 255 || name.equals(".") || name.equals("..")
                        || name.indexOf('/') >= 0 || name.indexOf('\\') >= 0 || name.indexOf(0) >= 0
                        || result.put(name.toLowerCase(Locale.ROOT), e) != null)
                    throw new IOException("Unsafe or duplicate file name in the selected folder.");
            }
            return result;
        }

        private Map<String, Entry> sub(Map<String, Entry> parent, String name) throws IOException {
            Entry dir = parent.get(name);
            if (dir == null || !dir.directory) throw incomplete();
            return list(dir.id);
        }

        void scan(String rootId) throws IOException {
            Map<String, Entry> root = list(rootId);
            if (root.containsKey("data")) root = sub(root, "data");
            boolean raw = root.containsKey("movie_xdelta") || root.containsKey("pack_xdelta");
            Map<String, Entry> files = sub(raw ? sub(root, "undub") : root, "files");
            // A full extracted disc isn't a prepared replacement folder.
            if (files.containsKey("lastworld.sel") || root.containsKey("sys")) throw incomplete();
            Map<String, File> disc = children(game);
            collect(sub(files, "sound"), "sound", disc.get("sound"), false, 0);
            for (String group : new String[]{"movie", "pack", "preload"}) {
                Map<String, Entry> source = raw ? sub(root, group + "_xdelta") : sub(files, group);
                if (raw && !group.equals("movie")) source = sub(source, "na");
                collect(source, group, disc.get(group), raw, 0);
            }
            if (movies != 18 || !destinations.contains("sound/lastworld.brsar")
                    || !destinations.contains("pack/filesystem.pk") || !destinations.contains("pack/filesystem.pkh")
                    || !destinations.contains("preload/boot.pk") || !destinations.contains("preload/boot.pkh"))
                throw incomplete();
            if (estimated > live.getParentFile().getUsableSpace() - RESERVE)
                throw new IOException("Make room for a separate copy of the Japanese voices (about 2.5 GB) and retry.");
        }

        // Resolve only files already present on the validated US disc. This
        // also obtains their exact spelling for case-sensitive Android storage.
        private Map<String, File> children(File base) throws IOException {
            if (base == null || !Files.isDirectory(base.toPath(), LinkOption.NOFOLLOW_LINKS)) throw incomplete();
            Map<String, File> originals = new TreeMap<>();
            File[] disc = base.listFiles();
            if (disc == null) throw incomplete();
            for (File f : disc) originals.put(f.getName().toLowerCase(Locale.ROOT), f);
            return originals;
        }

        private void collect(Map<String, Entry> entries, String group, File base,
                             boolean delta, int depth) throws IOException {
            if (depth > 24) throw incomplete();
            Map<String, File> originals = children(base);
            for (Map.Entry<String, Entry> item : entries.entrySet()) {
                progress.check();
                Entry e = item.getValue();
                String name = item.getKey();
                if (name.startsWith(".")) continue;
                if (e.directory) {
                    File child = originals.get(name);
                    if (group.equals("sound") && child != null
                            && Files.isDirectory(child.toPath(), LinkOption.NOFOLLOW_LINKS))
                        collect(list(e.id), group, child, false, depth + 1);
                    continue;
                }
                if (delta) {
                    if (!name.endsWith(".xdelta")) continue;
                    name = name.substring(0, name.length() - ".xdelta".length());
                }
                if (group.equals("pack") && !name.equals("filesystem.pk") && !name.equals("filesystem.pkh")) continue;
                if (group.equals("preload") && !name.equals("boot.pk") && !name.equals("boot.pkh")) continue;
                File original = originals.get(name);
                if (original == null || !Files.isRegularFile(original.toPath(), LinkOption.NOFOLLOW_LINKS)) {
                    if (delta) throw incomplete();
                    continue; // Ignore unrelated files, e.g. a PC thumbnail database.
                }
                String out = game.toPath().relativize(original.toPath()).toString().toLowerCase(Locale.ROOT);
                if (e.size < -1 || e.size == 0 || e.size >= LIMIT || !destinations.add(out)) throw incomplete();
                if (group.equals("movie")) movies++;
                Step step = new Step(e, original, out, delta);
                estimated += step.estimate();
                if (estimated > LIMIT) throw incomplete();
                // Verify the sound archive before copying the bulk of the overlay.
                if (out.equals("sound/lastworld.brsar")) steps.add(0, step);
                else steps.add(step);
            }
        }

        void write() throws IOException {
            byte[] buffer = new byte[512 * 1024];
            long done = 0;
            int index = 0;
            for (Step step : steps) {
                progress.check();
                String label = (step.delta ? "Patching " : "Copying ") + step.original.getName()
                        + "   ·   " + (++index) + " of " + steps.size();
                progress.update(label, (int) (99 * done / Math.max(1, estimated)));
                File target = new File(next, "files/" + step.path);
                Files.createDirectories(target.getParentFile().toPath());
                try (InputStream input = tree.open(step.source.id)) {
                    if (input == null) throw new IOException("Cannot open the selected voice files.");
                    if (step.delta) {
                        UndubDelta.apply(step.original, input, target, progress, step.source.size, LIMIT - written);
                    } else {
                        long room = next.getUsableSpace() - RESERVE;
                        try (FileOutputStream output = new FileOutputStream(target)) {
                            long length = 0;
                            long report = 8L << 20;
                            int n;
                            while ((n = input.read(buffer)) != -1) {
                                progress.check();
                                length += n;
                                if (n == 0 || length + written > LIMIT || (step.source.size >= 0 && length > step.source.size))
                                    throw incomplete();
                                if (length > room) throw new IOException("Storage is full. Free space and retry.");
                                output.write(buffer, 0, n);
                                if (length >= report) {
                                    long partial = done + Math.min(length, step.estimate());
                                    progress.update(label, (int) (99 * partial / Math.max(1, estimated)));
                                    report = length + (8L << 20);
                                }
                            }
                            if (step.source.size >= 0 && length != step.source.size) throw incomplete();
                        }
                    }
                }
                long length = target.length();
                written += length;
                if (length <= 0 || length >= LIMIT || written > LIMIT) throw incomplete();
                if (step.path.equals("sound/lastworld.brsar")) {
                    try (InputStream rsar = new FileInputStream(target)) {
                        if (rsar.read() != 'R' || rsar.read() != 'S' || rsar.read() != 'A' || rsar.read() != 'R')
                            throw incomplete();
                    }
                }
                if (next.getUsableSpace() < RESERVE) throw new IOException("Storage is full. Free space and retry.");
                done += step.estimate();
            }
        }
    }
}
