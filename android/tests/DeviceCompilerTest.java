// SPDX-License-Identifier: GPL-3.0-only
// Android 0.45, 2026-12-30.
package org.laststory.nativeport;

import java.io.File;
import java.io.IOException;
import java.io.RandomAccessFile;
import java.nio.file.Files;
import java.nio.file.Path;
import java.security.GeneralSecurityException;
import java.security.MessageDigest;
import java.util.Base64;
import javax.crypto.KeyGenerator;
import javax.crypto.SecretKey;

// Test doubles for the revision fingerprints, Android Keystore and build variant.
// The actual compiler, command runner, cache and library authentication are under test.
final class UsRevision {
    static String DOL, SEL;
    static String fingerprint(Path file) throws Exception {
        return Base64.getEncoder().encodeToString(
                MessageDigest.getInstance("SHA-256").digest(Files.readAllBytes(file)));
    }
}

final class AotKey {
    static SecretKey key;
    static SecretKey get(boolean create) throws GeneralSecurityException {
        if (create && key == null) key = KeyGenerator.getInstance("HmacSHA256").generateKey();
        return key;
    }
}

final class BuildVariant { static final String CODEGEN = "synthetic"; }

public final class DeviceCompilerTest {
    private static File game, bin, files, apk;
    private static final RvzImport.Listener QUIET = (done, total) -> { assert total == 232; };

    private static String prepare(File installer, RvzImport.Listener listener) throws IOException {
        return CachedCompiler.prepare(installer, bin, files, game, false, listener);
    }

    private static void reject(File installer, RvzImport.Listener listener, String reason) throws IOException {
        try {
            prepare(installer, listener);
            throw new AssertionError("Should have failed with " + reason);
        } catch (IOException e) {
            assert e.getMessage().contains(reason) : e;
        }
        assert !new File(files, "wiikit-build").exists();
        assert !AotIntegrity.present(game);
    }

    public static void main(String[] args) throws Exception {
        Path base = Path.of(args[0]);
        files = base.toFile();
        bin = base.resolve("native tools").toFile();
        apk = base.resolve("installer.apk").toFile();
        // The mock tools need only a few MiB, even on a small CI runner.
        game = new File(files, "game") {
            @Override public long getUsableSpace() { return WiiKitCompiler.RESERVE; }
        };
        Path dol = Files.createDirectories(game.toPath().resolve("sys")).resolve("main.dol");
        Path sel = Files.createDirectories(game.toPath().resolve("files")).resolve("LastWorld.sel");
        try (RandomAccessFile file = new RandomAccessFile(dol.toFile(), "rw")) {
            file.setLength(8178976);
        }
        UsRevision.DOL = UsRevision.fingerprint(dol);
        UsRevision.SEL = UsRevision.fingerprint(Files.write(sel, new byte[768]));
        Files.write(sel, new byte[767]);
        reject(apk, QUIET, "Expected the unmodified US LastWorld.sel");
        byte[] changed = new byte[768];
        changed[0] = 1;
        Files.write(sel, changed);
        reject(apk, QUIET, "Unexpected LastWorld.sel");
        Files.write(sel, new byte[768]);
        reject(base.resolve("bad.apk").toFile(), QUIET, "Invalid tool path");
        assert !base.resolve("escaped").toFile().exists();
        reject(apk, (done, total) -> { if (done == 5) throw new IOException("cancelled"); }, "cancelled");
        Path marker = Files.createFile(bin.toPath().resolve("fail"));
        reject(apk, QUIET, "recomp_010 failed (17). fixture compiler error");
        Files.delete(marker);
        assert AotKey.key == null;

        assert prepare(apk, QUIET).contains("cached for future");
        assert AotIntegrity.valid(game);
        assert prepare(apk, (n, t) -> { throw new AssertionError("Redundant build"); }) == null;
        Path output = game.toPath().resolve(AotIntegrity.IMAGE);
        Path record = game.toPath().resolve(AotIntegrity.IMAGE + ".mac");
        byte[] tag = Files.readAllBytes(record);
        tag[0] ^= 1;
        Files.write(record, tag);
        assert !AotIntegrity.valid(game);
        // A verified cache hit must work with the translator absent.
        Files.delete(bin.toPath().resolve("libtlsgen.so"));
        Files.delete(bin.toPath().resolve("libtlsclang.so"));
        assert prepare(apk, QUIET).contains("No recompilation");
        // A runtime update uses a fresh staging directory, with only the two
        // game inputs. It must relink from the app's cache without translation.
        File staging = new File(files, "update") {
            @Override public long getUsableSpace() { return WiiKitCompiler.RESERVE; }
        };
        for (String path : new String[]{"sys/main.dol", "files/LastWorld.sel"}) {
            Path target = staging.toPath().resolve(path);
            Files.createDirectories(target.getParent());
            Files.copy(game.toPath().resolve(path), target);
        }
        String update = CachedCompiler.prepare(base.resolve("update.apk").toFile(), bin, files,
                staging, false, (done, total) -> {
                    assert done == -1 || done == -2 || done == total : "Unexpected compile step " + done;
                });
        assert update.contains("No recompilation");
        assert AotIntegrity.valid(staging);
        assert new GameObjectCache(files, staging, "incompatible").lookup() == null;
        System.out.println("PASS update using cached code with a new runtime and no translator or compiler");
        assert AotIntegrity.valid(game);
        SecretKey key = AotKey.key;
        AotKey.key = null;
        assert !AotIntegrity.valid(game);
        assert AotKey.key == null;
        AotKey.key = key;
        assert output.toFile().setWritable(true);
        try (RandomAccessFile file = new RandomAccessFile(output.toFile(), "rw")) {
            file.seek(513);
            file.write(1);
        }
        assert !AotIntegrity.valid(game);
        Files.writeString(output, "invalid");
        try {
            AotIntegrity.sealOutput(game);
            throw new AssertionError("Should have rejected invalid output");
        } catch (IOException expected) { assert expected.getMessage().contains("valid ARM64"); }
        System.out.println("PASS input checks, scoped extraction, cancellation, failure recovery, 231 object commands, sealing, relink and cache validation");
    }
}
