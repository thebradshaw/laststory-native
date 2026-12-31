package org.laststory.nativeport;

import java.io.File;
import java.io.ByteArrayOutputStream;
import java.io.ByteArrayInputStream;
import java.util.Arrays;
import java.util.zip.ZipInputStream;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;

/** Run against a temporary directory using the host JDK. */
public final class GameFilesTest {
    private static void reject(File root, String reason) {
        try {
            GameFiles.verify(root);
            throw new AssertionError("Accepted " + reason);
        } catch (IOException expected) {
            // Invalid selections must stay out of the installed directory.
        }
    }

    public static void main(String[] args) throws Exception {
        Path root = new File(args[0]).toPath();
        Path sys = Files.createDirectories(root.resolve("sys"));
        Path files = Files.createDirectories(root.resolve("files"));
        Path nested = Files.createDirectories(files.resolve("Data")).resolve("fixture.txt");
        Files.write(sys.resolve("boot.bin"), new byte[0x440]);
        Files.write(sys.resolve("bi2.bin"), new byte[0x2000]);
        Files.write(files.resolve("LastWorld.sel"), new byte[9]);
        Files.write(nested, new byte[20]);
        ByteBuffer table = ByteBuffer.allocate(96);
        table.putInt(1 << 24).putInt(0).putInt(4);
        table.putInt(0).putInt(0).putInt(9);
        table.putInt((1 << 24) + 14).putInt(0).putInt(4);
        table.putInt(19).putInt(0).putInt(20);
        table.put("LastWorld.sel\0Data\0fixture.txt\0".getBytes(StandardCharsets.US_ASCII));
        Path fst = sys.resolve("fst.bin");
        Files.write(fst, table.array());
        GameFiles.verify(root.toFile());
        Files.write(sys.resolve("main.dol"), new byte[]{1, 2, 3, 4});
        Files.write(root.resolve("ticket.bin"), new byte[]{7});
        ByteArrayOutputStream data = new ByteArrayOutputStream();
        GameFiles.writeBuildInputs(root.toFile(), data);
        try (ZipInputStream zip = new ZipInputStream(new ByteArrayInputStream(data.toByteArray()))) {
            for (String name : new String[]{"sys/main.dol", "files/LastWorld.sel"}) {
                if (!name.equals(zip.getNextEntry().getName())
                        || !Arrays.equals(zip.readAllBytes(), Files.readAllBytes(root.resolve(name))))
                    throw new AssertionError("Unexpected export " + name);
            }
            if (zip.getNextEntry() != null) throw new AssertionError("Exported unrelated data");
        }
        Files.delete(sys.resolve("main.dol"));
        try {
            GameFiles.writeBuildInputs(root.toFile(), new ByteArrayOutputStream());
            throw new AssertionError("Accepted missing executable");
        } catch (IOException expected) {}
        System.out.println("PASS   Static build ZIP contains the two expected files only");
        Files.write(nested, new byte[19]);
        reject(root.toFile(), "short file");
        Files.delete(nested);
        reject(root.toFile(), "missing file");
        Files.write(nested, new byte[20]);
        for (int[] bad : new int[][] {{8, -1}, {8, 9999}, {32, 8}, {32, 1}, {36, 0xffffff},
                                     {48 + 14, 0x2e2e0000}, {48 + 14, 0x612f6200}}) {
            int saved = table.getInt(bad[0]);
            table.putInt(bad[0], bad[1]);
            Files.write(fst, table.array());
            reject(root.toFile(), "bad table entry at " + bad[0]);
            table.putInt(bad[0], saved);
        }
        Files.write(fst, table.array());
        GameFiles.verify(root.toFile());
        System.out.println("PASS   Complete extracted folder and nine invalid file lists");
    }
}
