package org.laststory.nativeport;

import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.Paths;
import java.security.MessageDigest;
import java.util.Arrays;
import java.util.Random;

/** Only synthetic bytes in a private temporary directory. */
public class SaveArchiveTest {
    private static byte[] backup(SaveArchive archive) throws IOException {
        ByteArrayOutputStream out = new ByteArrayOutputStream();
        archive.write(out);
        return out.toByteArray();
    }

    private static void check(boolean result) {
        if (!result) throw new AssertionError();
    }

    private interface Action { void run() throws IOException; }

    private static void rejects(Action action) {
        try { action.run(); }
        catch (IOException expected) { return; }
        throw new AssertionError("Accepted invalid save operation");
    }

    private static byte[] checksum(byte[] b) throws Exception {
        byte[] digest = MessageDigest.getInstance("SHA-256").digest(Arrays.copyOf(b, b.length - 32));
        System.arraycopy(digest, 0, b, b.length - 32, 32);
        return b;
    }

    private static void rejected(SaveArchive archive, byte[] data, byte[] expected) throws IOException {
        rejects(() -> archive.restore(new ByteArrayInputStream(data)));
        check(Arrays.equals(backup(archive), expected));
    }

    public static void main(String[] args) throws Exception {
        Path root = Paths.get(args[0]), dir = root.resolve(SaveArchive.DATA);
        if (args.length == 2) {
            rejects(() -> new SaveArchive(root.toFile()).close());
            return;
        }
        Files.createDirectories(dir);
        byte[] slot = new byte[137251];
        new Random(7).nextBytes(slot);
        Path game = Files.writeString(Files.createDirectories(root.resolve("game")).resolve("ticket.bin"), "private game data");
        Path sys = Files.writeString(Files.createDirectories(root.resolve("nand/sys")).resolve("other"), "private system data");
        Path banner = Files.write(dir.resolve("banner.bin"), new byte[]{1, 2});
        byte[] original;
        byte[] second;
        try (SaveArchive archive = new SaveArchive(root.toFile())) {
            rejects(() -> backup(archive)); // banner alone
            rejects(archive::undo);
            Files.write(dir.resolve("savedata.dat"), new byte[]{42});
            Files.write(dir.resolve("save00.dat"), slot);
            Files.write(dir.resolve("save12.dat"), new byte[]{30, 31});
            Files.write(dir.resolve("save_sys.dat"), new byte[]{0, 5, 10});
            original = backup(archive);
            // Header, five records, exactly the expected file contents and digest.
            check(original.length == 9 + 5*5 + 1+slot.length+2+3+2 + 32);

            Files.write(dir.resolve("save00.dat"), new byte[]{12});
            Files.delete(dir.resolve("save12.dat"));
            Files.delete(banner);
            second = backup(archive);

            // Truncation, trailing bytes, wrong title, unknown and duplicate IDs,
            // invalid length and corruption. Even checksummed malformed input fails.
            rejected(archive, Arrays.copyOf(original, 12), second);
            rejected(archive, Arrays.copyOf(original, original.length - 1), second);
            rejected(archive, Arrays.copyOf(original, original.length + 1), second);
            for (int offset : new int[]{0, 3, 6, 8, 9, 10, 14 + slot.length}) {
                byte[] fault = original.clone();
                fault[offset] = offset == 14 + slot.length ? 0 : (byte)255;
                rejected(archive, checksum(fault), second);
            }
            byte[] fault = original.clone();
            ByteBuffer.wrap(fault).putInt(10, Integer.MAX_VALUE);
            rejected(archive, checksum(fault), second);
            fault = original.clone();
            fault[85] ^= 1;
            rejected(archive, fault, second);
            rejects(() -> archive.restore(new ByteArrayInputStream(original) {
                @Override public void close() throws IOException { throw new IOException("provider close failed"); }
            }));
            check(Arrays.equals(backup(archive), second));
            check(!Files.exists(root.resolve("save-next")));

            Path foreign = Files.write(dir.resolve("foreign"), new byte[]{1});
            rejects(() -> backup(archive));
            rejects(() -> archive.restore(new ByteArrayInputStream(original)));
            check(Files.exists(foreign));
            Files.delete(foreign);
            if (!System.getProperty("os.name").startsWith("Windows")) {
                Files.createSymbolicLink(banner, game);
                rejects(() -> backup(archive));
                rejects(() -> archive.restore(new ByteArrayInputStream(original)));
                Files.delete(banner);
            }
            check(Arrays.equals(backup(archive), second));
            archive.restore(new ByteArrayInputStream(original));
            check(Arrays.equals(backup(archive), original));
            check(Arrays.equals(Files.readAllBytes(dir.resolve("save00.dat")), slot));
            archive.undo();
            check(Arrays.equals(backup(archive), second));
            archive.undo();
            check(Arrays.equals(backup(archive), original));
        }
        // A killed process can leave the previous directory pending on
        // either side of the atomic install. Opening for play must recover.
        Path pending = root.resolve("save-pending");
        Files.move(dir, pending);
        try (SaveArchive archive = new SaveArchive(root.toFile())) {
            check(Arrays.equals(backup(archive), original));
            check(!Files.exists(pending));
        }
        Files.move(dir, pending);
        Files.move(root.resolve("save-previous"), dir);
        try (SaveArchive archive = new SaveArchive(root.toFile())) {
            check(Arrays.equals(backup(archive), second));
            check(!Files.exists(pending));
            archive.undo();
            check(Arrays.equals(backup(archive), original));
        }
        try (SaveArchive archive = new SaveArchive(Files.createDirectory(root.resolve("fresh")).toFile())) {
            archive.restore(new ByteArrayInputStream(original));
            check(Arrays.equals(backup(archive), original));
            rejects(archive::undo);
        }
        check(Files.readString(game).equals("private game data"));
        check(Files.readString(sys).equals("private system data"));
    }
}
