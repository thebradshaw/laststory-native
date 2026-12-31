package org.laststory.nativeport;

import java.io.BufferedInputStream;
import java.io.BufferedOutputStream;
import java.io.Closeable;
import java.io.DataInputStream;
import java.io.DataOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.channels.FileChannel;
import java.nio.channels.FileLock;
import java.nio.channels.OverlappingFileLockException;
import java.nio.file.DirectoryStream;
import java.nio.file.Files;
import java.nio.file.LinkOption;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import java.nio.file.StandardOpenOption;
import java.security.DigestInputStream;
import java.security.DigestOutputStream;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.util.Locale;
import java.util.TreeMap;

/** Private regular-play data for the US title. No archive paths or compression. */
final class SaveArchive implements Closeable {
    // SLSE, title type 00010000. ios_init obtains these fields from the disc ticket.
    static final String DATA = "nand/title/00010000/534c5345/data";
    private static final long MAGIC = 0x544c5301534c5345L; // TLS, format 1, SLSE
    private static final int COUNT = 103, MAX_FILE = 16 << 20, MAX_BYTES = 64 << 20;
    private static final LinkOption NO_LINK = LinkOption.NOFOLLOW_LINKS;
    private final Path live, next, pending, previous;
    private final FileChannel lockFile;
    private final FileLock lock;

    static final class Problem extends IOException {
        Problem(String message) { super(message); }
    }

    SaveArchive(File files) throws IOException {
        Path root = files.toPath();
        live = root.resolve(DATA);
        next = root.resolve("save-next");
        pending = root.resolve("save-pending");
        previous = root.resolve("save-previous");
        lockFile = FileChannel.open(root.resolve("save.lock"), StandardOpenOption.CREATE,
                StandardOpenOption.WRITE, NO_LINK);
        try {
            FileLock held;
            try { held = lockFile.tryLock(); }
            catch (OverlappingFileLockException e) { held = null; }
            if (held == null) throw new Problem("Close the game or finish transferring saves and retry.");
            lock = held;
            for (Path path = live; !path.equals(root); path = path.getParent())
                if (Files.exists(path, NO_LINK) && !Files.isDirectory(path, NO_LINK))
                    throw new Problem("Unexpected save location. No changes made.");
            recover();
        } catch (IOException | RuntimeException error) {
            lockFile.close();
            throw error;
        }
    }

    @Override public void close() throws IOException {
        try { if (lock.isValid()) lock.release(); }
        finally { lockFile.close(); }
    }

    private static String filename(int id) throws IOException {
        if (id >= 0 && id < 100) return String.format(Locale.ROOT, "save%02d.dat", id);
        if (id == 100) return "save_sys.dat";
        if (id == 101) return "savedata.dat";
        if (id == 102) return "banner.bin";
        throw invalid();
    }

    private static Problem invalid() {
        return new Problem("Invalid or incomplete US save backup. Your current saves are unchanged.");
    }

    private static TreeMap<Integer, Path> contents(Path dir) throws IOException {
        TreeMap<Integer, Path> entries = new TreeMap<>();
        if (Files.notExists(dir, NO_LINK)) return entries;
        if (!Files.isDirectory(dir, NO_LINK)) throw invalid();
        try (DirectoryStream<Path> files = Files.newDirectoryStream(dir)) {
            for (Path file : files) {
                String name = file.getFileName().toString();
                int id = name.matches("save[0-9]{2}\\.dat") ? Integer.parseInt(name.substring(4, 6))
                        : name.equals("save_sys.dat") ? 100 : name.equals("savedata.dat") ? 101
                        : name.equals("banner.bin") ? 102 : -1;
                if (id < 0 || !Files.isRegularFile(file, NO_LINK))
                    throw new Problem("Unexpected files in save storage. No saves were replaced.");
                entries.put(id, file);
            }
        }
        return entries;
    }

    private static MessageDigest sha256() {
        try { return MessageDigest.getInstance("SHA-256"); }
        catch (NoSuchAlgorithmException impossible) { throw new AssertionError(impossible); }
    }

    private static void copy(InputStream in, OutputStream out, byte[] buffer, int size) throws IOException {
        while (size > 0) {
            int n = in.read(buffer, 0, Math.min(buffer.length, size));
            if (n <= 0) throw invalid();
            out.write(buffer, 0, n);
            size -= n;
        }
    }

    void write(OutputStream target) throws IOException {
        TreeMap<Integer, Path> entries = contents(live);
        if (entries.isEmpty() || entries.firstKey() == 102)
            throw new Problem("No game saves yet. Save in regular Play before backing up.");
        byte[] buffer = new byte[65536];
        MessageDigest hash = sha256();
        DigestOutputStream digest = new DigestOutputStream(new BufferedOutputStream(target), hash);
        DataOutputStream out = new DataOutputStream(digest);
        out.writeLong(MAGIC);
        out.writeByte(entries.size());
        int left = MAX_BYTES;
        for (int id : entries.keySet()) {
            Path file = entries.get(id);
            long size = Files.size(file);
            if (size < 1 || size > MAX_FILE || size > left)
                throw new Problem("A local save is empty or too large to back up.");
            left -= (int)size;
            out.writeByte(id);
            out.writeInt((int)size);
            try (InputStream in = Files.newInputStream(file, NO_LINK)) {
                copy(in, out, buffer, (int)size);
                if (in.read() != -1) throw new IOException("Save changed during backup.");
            }
        }
        digest.on(false);
        out.write(hash.digest());
        out.flush();
    }

    private void stage(InputStream source) throws IOException {
        byte[] buffer = new byte[65536];
        MessageDigest hash = sha256();
        DigestInputStream digest = new DigestInputStream(new BufferedInputStream(source), hash);
        DataInputStream in = new DataInputStream(digest);
        if (in.readLong() != MAGIC) throw invalid();
        int count = in.readUnsignedByte();
        if (count < 1 || count > COUNT) throw invalid();
        int left = MAX_BYTES, last = -1;
        for (int i = 0; i < count; ++i) {
            int id = in.readUnsignedByte(), size = in.readInt();
            if (id <= last || (i == 0 && id == 102) || size < 1 || size > MAX_FILE || size > left)
                throw invalid();
            last = id;
            left -= size;
            try (FileOutputStream file = new FileOutputStream(next.resolve(filename(id)).toFile())) {
                copy(in, file, buffer, size);
                file.getFD().sync();
            }
        }
        digest.on(false);
        byte[] expected = new byte[32];
        in.readFully(expected);
        if (!MessageDigest.isEqual(expected, hash.digest()) || in.read() != -1) throw invalid();
    }

    private static void clear(Path dir) throws IOException {
        if (Files.notExists(dir, NO_LINK)) return;
        for (Path file : contents(dir).values()) Files.delete(file);
        Files.delete(dir);
    }

    // Moving a complete directory into the live location is the commit point.
    // On process death either restore the original or retain it for Undo.
    private void recover() throws IOException {
        if (!Files.exists(pending, NO_LINK)) return;
        if (!Files.isDirectory(pending, NO_LINK)) throw invalid();
        if (Files.notExists(live, NO_LINK)) {
            Files.move(pending, live, StandardCopyOption.ATOMIC_MOVE);
        } else {
            clear(previous);
            Files.move(pending, previous, StandardCopyOption.ATOMIC_MOVE);
        }
    }

    private void commit(Path incoming) throws IOException {
        contents(live); // avoid replacing unrecognised data
        contents(previous);
        Files.createDirectories(live.getParent());
        if (Files.exists(live, NO_LINK))
            Files.move(live, pending, StandardCopyOption.ATOMIC_MOVE);
        try {
            Files.move(incoming, live, StandardCopyOption.ATOMIC_MOVE);
        } finally {
            recover();
        }
    }

    void restore(InputStream source) throws IOException {
        try {
            try (InputStream input = source) {
                clear(next);
                Files.createDirectory(next);
                stage(input);
            }
            commit(next);
        } finally {
            clear(next);
        }
    }

    void undo() throws IOException {
        if (contents(previous).isEmpty())
            throw new Problem("There are no earlier saves on this installation.");
        commit(previous);
    }
}
