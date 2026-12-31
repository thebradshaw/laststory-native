package org.laststory.nativeport;

import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.DirectoryStream;
import java.nio.file.Files;
import java.nio.file.LinkOption;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import java.security.GeneralSecurityException;
import java.security.MessageDigest;
import java.security.ProviderException;
import java.util.ArrayList;
import java.util.Collections;
import java.util.List;
import java.util.Locale;
import javax.crypto.Mac;
import javax.crypto.SecretKey;

/**
 * One committed set of game objects, outside the replaceable game directory.
 * Only the launcher import worker writes here. A new build uses the other slot
 * until the single atomic commit of both the slot number and its authentication tag.
 */
final class GameObjectCache {
    static final List<String> NAMES;
    static {
        List<String> names = new ArrayList<>();
        for (int i = 0; i < 228; ++i) names.add(String.format(Locale.ROOT, "recomp_%03d.o", i));
        // Link in the same order as WiiKitCompiler.build, not directory order.
        Collections.addAll(names, "table.o", "hooks.o", "rso.o");
        NAMES = Collections.unmodifiableList(names);
    }

    private final Path files, game, index;
    private final String codegen;
    private final byte[] buffer = new byte[65536];

    GameObjectCache(File files, File game, String codegen) {
        this.files = files.toPath();
        this.game = game.toPath();
        this.index = this.files.resolve("wiikit-objects.mac");
        this.codegen = codegen;
    }

    private Path folder(int slot) { return files.resolve("wiikit-objects-" + slot); }

    private byte[] committed() throws IOException {
        if (!Files.isRegularFile(index, LinkOption.NOFOLLOW_LINKS) || Files.size(index) != 33) return null;
        byte[] record = Files.readAllBytes(index);
        return record.length == 33 && (record[0] == 0 || record[0] == 1) ? record : null;
    }

    // A separate digest for each file keeps boundaries unambiguous. Names and
    // order are fixed by the application. Never accept a path or flag from disk.
    private void include(MessageDigest digest, Path file) throws IOException, GeneralSecurityException {
        if (!Files.isRegularFile(file, LinkOption.NOFOLLOW_LINKS) || Files.size(file) == 0)
            throw new IOException("Missing WiiKit input.");
        MessageDigest hash = MessageDigest.getInstance("SHA-256");
        try (InputStream in = Files.newInputStream(file, LinkOption.NOFOLLOW_LINKS)) {
            int count;
            while ((count = in.read(buffer)) != -1) hash.update(buffer, 0, count);
        }
        digest.update(hash.digest());
    }

    private byte[] record(int slot, SecretKey key) throws IOException, GeneralSecurityException {
        Path dir = folder(slot);
        if (!Files.isDirectory(dir, LinkOption.NOFOLLOW_LINKS)) throw new IOException("Missing ARM64 cache.");
        if (key == null) throw new IOException("No ARM64 cache key.");
        MessageDigest digest = MessageDigest.getInstance("SHA-256");
        digest.update((byte) slot);
        digest.update(codegen.getBytes(StandardCharsets.US_ASCII));
        include(digest, game.resolve("sys/main.dol"));
        include(digest, game.resolve("files/LastWorld.sel"));
        for (String name : NAMES) {
            digest.update(name.getBytes(StandardCharsets.US_ASCII));
            include(digest, dir.resolve(name));
        }
        Mac mac = Mac.getInstance("HmacSHA256");
        mac.init(key);
        mac.update("wiikit-objects-v1".getBytes(StandardCharsets.US_ASCII));
        byte[] tag = mac.doFinal(digest.digest());
        byte[] result = new byte[33];
        result[0] = (byte) slot;
        System.arraycopy(tag, 0, result, 1, 32);
        return result;
    }

    Path lookup() throws IOException {
        try {
            byte[] stored = committed();
            if (stored == null) return null;
            SecretKey key = AotKey.get(false);
            if (key == null) return null;
            try {
                return MessageDigest.isEqual(stored, record(stored[0], key)) ? folder(stored[0]) : null;
            } catch (IOException damaged) {
                return null; // truncated or incomplete object set
            }
        } catch (GeneralSecurityException | ProviderException error) {
            throw new IOException("Cannot check the ARM64 cache. Unlock the device and retry.", error);
        }
    }

    // Called synchronously after the linker exits, before the compiler removes
    // its temporary directory. Move the files on the same private filesystem.
    int stage(Path work) throws IOException {
        byte[] old = committed();
        int slot = old == null ? 0 : 1 - old[0];
        Path dir = folder(slot);
        remove(dir);
        Files.createDirectory(dir);
        for (String name : NAMES) {
            Path source = work.resolve(name);
            if (!Files.isRegularFile(source, LinkOption.NOFOLLOW_LINKS) || Files.size(source) == 0
                    || !source.toFile().setReadOnly()) throw new IOException("Incomplete ARM64 cache.");
            Files.move(source, dir.resolve(name), StandardCopyOption.ATOMIC_MOVE);
        }
        return slot;
    }

    void publish(int slot) throws IOException {
        Path next = files.resolve("wiikit-objects.next");
        try {
            byte[] bytes = record(slot, AotKey.get(false));
            Files.deleteIfExists(next);
            Files.write(next, bytes, java.nio.file.StandardOpenOption.CREATE_NEW);
            Files.move(next, index, StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING);
        } catch (GeneralSecurityException | ProviderException error) {
            throw new IOException("Could not authenticate the ARM64 cache.", error);
        }
    }

    void discardUncommitted() {
        try {
            byte[] stored = committed();
            for (int slot = 0; slot < 2; ++slot)
                if (stored == null || stored[0] != slot) remove(folder(slot));
            Files.deleteIfExists(files.resolve("wiikit-objects.next"));
        } catch (IOException ignored) { /* retry at next launch */ }
    }

    static void remove(Path path) throws IOException {
        if (Files.isDirectory(path, LinkOption.NOFOLLOW_LINKS)) {
            try (DirectoryStream<Path> entries = Files.newDirectoryStream(path)) {
                for (Path child : entries) remove(child);
            }
        }
        Files.deleteIfExists(path);
    }
}
