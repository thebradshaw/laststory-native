package org.laststory.nativeport;

import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Enumeration;
import java.util.List;
import java.util.concurrent.TimeUnit;
import java.util.zip.ZipEntry;
import java.util.zip.ZipFile;

/** Keep WiiKit's verified input, toolchain and output checks on both paths. */
final class CachedCompiler implements RvzImport.Listener {
    private static final int TOTAL = 232;
    private static final String PREFIX = "assets/wiikit/ld/";
    private final GameObjectCache cache;
    private final Path work;
    private final RvzImport.Listener listener;
    private boolean first;
    private int staged = -1;
    private boolean built;

    private CachedCompiler(File files, File game, boolean force, RvzImport.Listener listener) {
        this.cache = new GameObjectCache(files, game, BuildVariant.CODEGEN);
        this.work = files.toPath().resolve("wiikit-build");
        this.listener = listener;
        first = !force;
    }

    // The pinned compiler has a cancellable preflight callback. Return through
    // that boundary only on a verified hit, before gen or Clang has started.
    private static final class Reuse extends IOException {
        final Path objects;
        Reuse(Path objects) { this.objects = objects; }
    }

    @Override public void progress(long done, long total) throws IOException {
        if (first && done == 0 && total == TOTAL) {
            first = false; // the translator can also report zero while waiting
            listener.progress(-1, TOTAL);
            Path objects = cache.lookup();
            if (objects != null) throw new Reuse(objects);
        }
        listener.progress(done, total);
        // 231 is a poll while linking. Only 232 means the linker has exited.
        if (done == TOTAL && total == TOTAL && !built) {
            built = true;
            try {
                staged = cache.stage(work);
            } catch (IOException unavailable) {
                // The linked library is still usable. Tell the user when ready.
            }
        }
    }

    static String prepare(File apk, File bin, File files, File game, boolean force,
                          RvzImport.Listener listener) throws IOException {
        CachedCompiler job = new CachedCompiler(files, game, force, listener);
        Path link = files.toPath().resolve("wiikit-link");
        job.cache.discardUncommitted();
        try {
            GameObjectCache.remove(link);
            try {
                // prepare verifies both US game hashes, clears interrupted build
                // files and checks the installed library before progress(0,232).
                new WiiKitCompiler(apk, bin, files, job).prepare(game);
            } catch (Reuse hit) {
                job.relink(apk, bin, game, link, hit.objects);
                return "Updated using cached ARM64 code. No recompilation needed.";
            }
            if (!job.built) return null; // ordinary launch with a valid library
            if (job.staged >= 0) {
                try {
                    // prepare has now sealed and installed the library.
                    job.cache.publish(job.staged);
                    return "ARM64 code compiled and cached for future updates.";
                } catch (IOException unavailable) { /* retain existing cache */ }
            }
            return "ARM64 code compiled. Could not save the cache for future updates.";
        } finally {
            job.cache.discardUncommitted();
            try { GameObjectCache.remove(link); } catch (IOException ignored) { /* next launch */ }
        }
    }

    // Only linker inputs from the installed APK. No generated source, Python
    // runtime or C++ headers need to be unpacked during an engine update.
    private static List<String> linkerFlags(File apk, Path link) throws IOException {
        Path ld = Files.createDirectory(link.resolve("ld"));
        try (ZipFile zip = new ZipFile(apk)) {
            for (Enumeration<? extends ZipEntry> entries = zip.entries(); entries.hasMoreElements();) {
                ZipEntry entry = entries.nextElement();
                if (entry.isDirectory() || !entry.getName().startsWith(PREFIX)) continue;
                String name = entry.getName().substring(PREFIX.length());
                if (!name.matches("[A-Za-z0-9_+.-]+") || name.equals(".") || name.equals(".."))
                    throw new IOException("Invalid WiiKit linker input.");
                try (InputStream in = zip.getInputStream(entry)) {
                    Files.copy(in, ld.resolve(name));
                }
            }
            ZipEntry flags = zip.getEntry("assets/wiikit/link.txt");
            if (flags == null) throw new IOException("Missing WiiKit linker settings.");
            Path path = link.resolve("link.txt");
            try (InputStream in = zip.getInputStream(flags)) { Files.copy(in, path); }
            String text = new String(Files.readAllBytes(path), StandardCharsets.UTF_8);
            return Arrays.asList(text.trim().split("\\s+"));
        }
    }

    private void relink(File apk, File bin, File game, Path link, Path objects) throws IOException {
        listener.progress(-2, TOTAL);
        Files.createDirectory(link);
        List<String> command = new ArrayList<>();
        command.add(new File(bin, "libtlslld.so").getAbsolutePath());
        List<String> flags = linkerFlags(apk, link);
        int index = flags.indexOf("@GAME@");
        if (index < 0 || index != flags.lastIndexOf("@GAME@"))
            throw new IOException("Invalid WiiKit linker settings.");
        command.addAll(flags.subList(0, index));
        for (String name : GameObjectCache.NAMES)
            command.add(objects.resolve(name).toAbsolutePath().toString());
        command.addAll(flags.subList(index + 1, flags.size()));
        command.addAll(Arrays.asList("-L" + bin.getAbsolutePath(), "-o", AotIntegrity.IMAGE));
        ProcessBuilder builder = new ProcessBuilder(command).directory(link.toFile()).redirectErrorStream(true)
                .redirectOutput(link.resolve("link.log").toFile());
        builder.environment().put("LD_LIBRARY_PATH", bin.getAbsolutePath());
        builder.environment().put("TMPDIR", link.toAbsolutePath().toString());
        Process proc = builder.start();
        try {
            while (!proc.waitFor(100, TimeUnit.MILLISECONDS)) listener.progress(-2, TOTAL);
            if (proc.exitValue() != 0)
                throw new IOException("ARM64 relink failed (" + proc.exitValue() + "). Check storage and retry.");
        } catch (InterruptedException interrupted) {
            Thread.currentThread().interrupt();
            throw new IOException("ARM64 relink interrupted.", interrupted);
        } finally {
            if (proc.isAlive()) {
                proc.destroyForcibly();
                try { proc.waitFor(); } catch (InterruptedException e) { Thread.currentThread().interrupt(); }
            }
        }
        listener.progress(TOTAL, TOTAL);
        if (!link.resolve(AotIntegrity.IMAGE).toFile().setReadOnly())
            throw new IOException("Could not protect the game library.");
        AotIntegrity.sealOutput(link.toFile());
        listener.progress(TOTAL, TOTAL);
        for (String name : new String[]{AotIntegrity.IMAGE, AotIntegrity.IMAGE + ".mac"})
            Files.move(link.resolve(name), game.toPath().resolve(name),
                    StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING);
    }
}
