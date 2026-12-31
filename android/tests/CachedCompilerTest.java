package org.laststory.nativeport;

import java.io.File;
import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.zip.ZipEntry;
import java.util.zip.ZipOutputStream;
import javax.crypto.SecretKey;
import javax.crypto.spec.SecretKeySpec;

// Simulate the pinned compiler's synchronous callbacks and Keystore boundary.
// The cache, worker-facing prepare method and linker invocation are production code.
final class BuildVariant { static String CODEGEN = "tool-1"; }
final class RvzImport { interface Listener { void progress(long n, long total) throws IOException; } }
final class AotKey {
    static SecretKey key = new SecretKeySpec(new byte[32], "HmacSHA256");
    static SecretKey get(boolean create) throws java.security.GeneralSecurityException {
        if (key == null) throw new java.security.KeyStoreException();
        return key;
    }
}
final class AotIntegrity {
    static final String IMAGE = "tls-wiikit26.so";
    static void sealOutput(File root) throws IOException {
        Path image = root.toPath().resolve(IMAGE);
        if (!Files.isRegularFile(image) || Files.size(image) == 0) throw new IOException("bad output");
        Files.writeString(root.toPath().resolve(IMAGE + ".mac"), "sealed");
    }
}
final class WiiKitCompiler {
    static int builds;
    static boolean failSeal;
    final RvzImport.Listener listener;
    final Path work;
    WiiKitCompiler(File apk, File bin, File files, RvzImport.Listener listener) {
        this.listener = listener;
        work = files.toPath().resolve("wiikit-build");
    }
    void prepare(File game) throws IOException {
        GameObjectCache.remove(work);
        if (new File(game, AotIntegrity.IMAGE).exists()) return;
        listener.progress(0, 232);
        ++builds;
        Files.createDirectory(work);
        try {
            listener.progress(0, 232);
            for (String name : GameObjectCache.NAMES) Files.writeString(work.resolve(name), name + builds);
            listener.progress(231, 232);
            assert Files.isRegularFile(work.resolve("rso.o"));
            listener.progress(232, 232);
            if (failSeal) throw new IOException("seal");
            Files.writeString(game.toPath().resolve(AotIntegrity.IMAGE), "cold");
            AotIntegrity.sealOutput(game);
        } finally { GameObjectCache.remove(work); }
    }
}

public final class CachedCompilerTest {
    static File apk, bin, files, game;
    static final RvzImport.Listener QUIET = (n, total) -> {};
    static String prepare(boolean force, RvzImport.Listener progress) throws IOException {
        return CachedCompiler.prepare(apk, bin, files, game, force, progress);
    }
    static void upgrade() throws IOException {
        Files.deleteIfExists(game.toPath().resolve(AotIntegrity.IMAGE));
        Files.deleteIfExists(game.toPath().resolve(AotIntegrity.IMAGE + ".mac"));
    }
    static void cold() throws IOException {
        upgrade();
        int before = WiiKitCompiler.builds;
        assert prepare(false, QUIET).contains("cached for future");
        assert WiiKitCompiler.builds == before + 1;
    }
    static void warm() throws IOException {
        upgrade();
        int before = WiiKitCompiler.builds;
        assert prepare(false, (n, t) -> { assert n < 0 || n == t; }).contains("No recompilation");
        assert Files.readString(game.toPath().resolve(AotIntegrity.IMAGE)).equals("new-engine");
        assert Files.readString(game.toPath().resolve(AotIntegrity.IMAGE + ".mac")).equals("sealed");
        assert WiiKitCompiler.builds == before;
    }
    static void expectFailure(boolean force, RvzImport.Listener listener, String text) throws IOException {
        upgrade();
        try { prepare(force, listener); throw new AssertionError("expected " + text); }
        catch (IOException e) { assert e.getMessage().contains(text) : e; }
        assert !Files.exists(game.toPath().resolve(AotIntegrity.IMAGE));
    }
    public static void main(String[] args) throws Exception {
        Path base = Path.of(args[0]);
        files = base.toFile();
        game = Files.createDirectory(base.resolve("game")).toFile();
        Path dol = Files.writeString(Files.createDirectories(game.toPath().resolve("sys")).resolve("main.dol"), "game");
        Path sel = Files.writeString(Files.createDirectories(game.toPath().resolve("files")).resolve("LastWorld.sel"), "sel");
        apk = base.resolve("base.apk").toFile();
        bin = Files.createDirectory(base.resolve("lib")).toFile();
        try (ZipOutputStream zip = new ZipOutputStream(Files.newOutputStream(apk.toPath()))) {
            zip.putNextEntry(new ZipEntry("assets/wiikit/ld/entry.cpp.o"));
            zip.write("new-engine".getBytes());
            zip.putNextEntry(new ZipEntry("assets/wiikit/link.txt"));
            zip.write("-flavor gnu @GAME@ ld/entry.cpp.o".getBytes());
        }
        Path lld = bin.toPath().resolve("libtlslld.so");
        String cmd = "#!/bin/sh\nset -eu\n[ \"$#\" = 237 ]\n[ \"$1 $2\" = '-flavor gnu' ]\nshift 2\n"
                + "[ \"${1##*/}\" = recomp_000.o ]\nshift 227\n"
                + "[ \"${1##*/} ${2##*/} ${3##*/} ${4##*/}\" = 'recomp_227.o table.o hooks.o rso.o' ]\n"
                + "[ \"$6\" = \"-L$LD_LIBRARY_PATH\" ]\n[ \"$7\" = -o ]\ncat \"$5\" > \"$8\"\n";
        Files.writeString(lld,cmd);
        assert lld.toFile().setExecutable(true);
        cold();
        assert prepare(false, QUIET) == null;
        warm();
        GameObjectCache cache = new GameObjectCache(files, game, BuildVariant.CODEGEN);
        Path original = cache.lookup();
        assert original != null;
        // Simulate a kill before publishing and a failure after staging.
        Files.createDirectories(base.resolve("wiikit-objects-1"));
        Files.writeString(base.resolve("wiikit-objects.next"), "lost");
        warm();
        assert !Files.exists(base.resolve("wiikit-objects-1"));
        WiiKitCompiler.failSeal = true;
        expectFailure(true, QUIET, "seal");
        WiiKitCompiler.failSeal = false;
        assert original.equals(cache.lookup());
        Files.writeString(lld, "#!/bin/sh\nexit 7\n");
        expectFailure(false, QUIET, "relink failed");
        Files.writeString(lld, "#!/bin/sh\nexec sleep 10\n");
        int[] polls = {0};
        expectFailure(false, (n,t) -> { if (n == -2 && ++polls[0] == 2) throw new IOException("cancelled"); }, "cancelled");
        assert !Files.exists(base.resolve("wiikit-link"));
        Files.writeString(lld,cmd);
        warm();
        int before = WiiKitCompiler.builds;
        SecretKey saved = AotKey.key;
        AotKey.key = null;
        expectFailure(false, QUIET, "Unlock");
        assert WiiKitCompiler.builds == before;
        AotKey.key = saved;
        warm();
        // On-disk integrity and identity checks apply to every object and both inputs.
        Path object = cache.lookup().resolve("recomp_100.o");
        Files.delete(object);
        Files.writeString(object, "tamper");
        cold();
        object = cache.lookup().resolve("table.o");
        Files.delete(object);
        Files.createSymbolicLink(object, dol);
        cold();
        assert Files.readString(dol).equals("game");
        Files.delete(cache.lookup().resolve("hooks.o"));
        cold();
        Files.writeString(base.resolve("wiikit-objects.mac"), "truncated");
        cold();
        Files.writeString(dol, "changed");
        cold();
        Files.writeString(sel, "changed");
        cold();
        BuildVariant.CODEGEN = "tool-2";
        cold();
        warm();
        upgrade();
        before = WiiKitCompiler.builds;
        assert prepare(true, QUIET).contains("cached for future");
        assert WiiKitCompiler.builds == before + 1;
        warm();
        System.out.println("PASS cache seed, reuse, no-op, commit interruption, failed seal, failed link, cancel, retry, locked key, corruption, symlink, input changes, toolchain change, force");
    }
}
