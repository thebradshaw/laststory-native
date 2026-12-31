// SPDX-License-Identifier: GPL-3.0-only
// Android 0.44, 2026-12-29.
package org.laststory.nativeport;

import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.LinkOption;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Base64;
import java.util.Enumeration;
import java.util.Iterator;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.concurrent.TimeUnit;
import java.util.zip.ZipEntry;
import java.util.zip.ZipFile;

/** Translates the verified US inputs and runs the installed ARM64 tools in private storage. */
final class WiiKitCompiler {
    static final long RESERVE = 512L << 20;
    private static final String PREFIX = "assets/wiikit/";
    private static final int TOTAL = GameObjectCache.NAMES.size() + 1;

    private final File apk, bin;
    private final Path work;
    private final RvzImport.Listener listener;
    private final Map<Process, String> pending = new LinkedHashMap<>();

    WiiKitCompiler(File apk, File bin, File filesDir, RvzImport.Listener listener) {
        this.apk = apk;
        this.bin = bin;
        this.work = filesDir.toPath().toAbsolutePath().resolve("wiikit-build");
        this.listener = listener;
    }

    private static void check(Path input, long size, String expected) throws IOException {
        if (!Files.isRegularFile(input, LinkOption.NOFOLLOW_LINKS) || Files.size(input) != size)
            throw new IOException("Expected the unmodified US " + input.getFileName() + ".");
        try (InputStream in = Files.newInputStream(input, LinkOption.NOFOLLOW_LINKS)) {
            MessageDigest digest = MessageDigest.getInstance("SHA-256");
            byte[] buffer = new byte[65536];
            int count;
            while ((count = in.read(buffer)) != -1) digest.update(buffer, 0, count);
            if (!MessageDigest.isEqual(digest.digest(), Base64.getDecoder().decode(expected)))
                throw new IOException("Unexpected " + input.getFileName() + ". Select an unmodified US copy.");
        } catch (NoSuchAlgorithmException e) {
            throw new IOException("Cannot verify game inputs.", e);
        }
    }

    void prepare(File game) throws IOException {
        Path dol = game.toPath().resolve("sys/main.dol");
        Path sel = game.toPath().resolve("files/LastWorld.sel");
        check(dol, 8178976, UsRevision.DOL);
        check(sel, 768, UsRevision.SEL);
        GameObjectCache.remove(work);
        if (AotIntegrity.valid(game)) return;
        if (game.getUsableSpace() < RESERVE)
            throw new IOException("WiiKit needs 512 MiB free for compilation. Free space and retry.");

        // The cache can request a relink here, after both inputs have been checked.
        listener.progress(0, TOTAL);
        Files.createDirectory(work);
        try {
            build(dol, sel);
            // Only a completed link may trigger staging of the generated objects.
            listener.progress(TOTAL, TOTAL);
            if (!work.resolve(AotIntegrity.IMAGE).toFile().setReadOnly())
                throw new IOException("Could not protect the game library.");
            AotIntegrity.sealOutput(work.toFile());
            for (String name : new String[]{AotIntegrity.IMAGE, AotIntegrity.IMAGE + ".mac"})
                Files.move(work.resolve(name), game.toPath().resolve(name),
                        StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING);
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
            throw new IOException("WiiKit compilation interrupted.", e);
        } finally {
            stopWorkers();
            try { GameObjectCache.remove(work); } catch (IOException ignored) { /* retry next launch */ }
        }
    }

    private void extract() throws IOException {
        try (ZipFile zip = new ZipFile(apk)) {
            for (Enumeration<? extends ZipEntry> entries = zip.entries(); entries.hasMoreElements();) {
                ZipEntry entry = entries.nextElement();
                if (entry.isDirectory() || !entry.getName().startsWith(PREFIX)) continue;
                String name = entry.getName().substring(PREFIX.length());
                Path path = work.resolve(name).normalize();
                if (!path.startsWith(work) || path.equals(work) || name.startsWith("/") || name.contains("\\"))
                    throw new IOException("Invalid tool path.");
                Files.createDirectories(path.getParent());
                try (InputStream in = zip.getInputStream(entry)) { Files.copy(in, path); }
            }
        }
    }

    private List<String> flags(String name) throws IOException {
        String text = new String(Files.readAllBytes(work.resolve(name)), StandardCharsets.UTF_8);
        return Arrays.asList(text.trim().split("\\s+"));
    }

    private void build(Path dol, Path sel) throws IOException, InterruptedException {
        extract();
        Path source = work.resolve("source");
        start("gen", "translation", Arrays.asList(
                dol.toAbsolutePath().toString(), sel.toAbsolutePath().toString(), source.toString()));
        waitForOne(0);
        String[] generated = source.toFile().list((dir, name) -> name.endsWith(".cpp"));
        if (generated == null || generated.length != GameObjectCache.NAMES.size())
            throw new IOException("Incomplete WiiKit translation. Check your game revision.");

        int workers = Math.max(1, Math.min(3, Runtime.getRuntime().availableProcessors() - 1));
        int completed = 0;
        List<String> cc = flags("cc1.txt");
        // The fixed order must also be used by CachedCompiler.relink.
        for (String object : GameObjectCache.NAMES) {
            String stem = object.substring(0, object.length() - 2);
            if (!Files.isRegularFile(source.resolve(stem + ".cpp"), LinkOption.NOFOLLOW_LINKS))
                throw new IOException("Missing WiiKit translation unit " + stem + ".");
            if (pending.size() >= workers) waitForOne(++completed);
            List<String> args = new ArrayList<>(cc);
            args.addAll(Arrays.asList("source/" + stem + ".cpp", "-o", object));
            start("clang", stem, args);
        }
        while (!pending.isEmpty()) waitForOne(++completed);

        List<String> link = new ArrayList<>(flags("link.txt"));
        int index = link.indexOf("@GAME@");
        if (index < 0 || index != link.lastIndexOf("@GAME@"))
            throw new IOException("Invalid WiiKit linker settings.");
        link.remove(index);
        link.addAll(index, GameObjectCache.NAMES);
        link.addAll(Arrays.asList("-L" + bin.getAbsolutePath(), "-o", AotIntegrity.IMAGE));
        start("lld", "link", link);
        waitForOne(completed);
    }

    private void start(String tool, String step, List<String> args) throws IOException {
        List<String> command = new ArrayList<>();
        command.add(new File(bin, "libtls" + tool + ".so").getAbsolutePath());
        command.addAll(args);
        ProcessBuilder builder = new ProcessBuilder(command).directory(work.toFile()).redirectErrorStream(true)
                .redirectOutput(work.resolve(step + ".log").toFile());
        builder.environment().put("LD_LIBRARY_PATH", bin.getAbsolutePath());
        builder.environment().put("TMPDIR", work.toString());
        try {
            pending.put(builder.start(), step);
        } catch (IOException unavailable) {
            throw new IOException("Android could not start " + step + ". Check storage and reinstall the APK.", unavailable);
        }
    }

    private void waitForOne(int done) throws IOException, InterruptedException {
        while (true) {
            listener.progress(done, TOTAL);
            Iterator<Map.Entry<Process, String>> entries = pending.entrySet().iterator();
            while (entries.hasNext()) {
                Map.Entry<Process, String> job = entries.next();
                Process process = job.getKey();
                if (process.isAlive()) continue;
                String step = job.getValue();
                entries.remove();
                if (process.exitValue() != 0)
                    throw new IOException("WiiKit " + step + " failed (" + process.exitValue() + "). " + detail(step));
                return;
            }
            pending.keySet().iterator().next().waitFor(100, TimeUnit.MILLISECONDS);
        }
    }

    private String detail(String step) {
        // Bound the diagnostic even if a compiler emitted a very large log.
        try (InputStream in = Files.newInputStream(work.resolve(step + ".log"))) {
            byte[] sample = new byte[512];
            int n = in.read(sample);
            if (n > 0) return new String(sample, 0, n, StandardCharsets.UTF_8).trim().split("\n", 2)[0];
        } catch (IOException ignored) { /* keep the step and exit code */ }
        return "Check storage and retry.";
    }

    private void stopWorkers() {
        for (Process process : pending.keySet()) if (process.isAlive()) process.destroyForcibly();
        boolean interrupted = false;
        for (Process process : pending.keySet()) {
            while (process.isAlive()) {
                try { process.waitFor(); } catch (InterruptedException e) { interrupted = true; }
            }
        }
        pending.clear();
        if (interrupted) Thread.currentThread().interrupt();
    }
}
