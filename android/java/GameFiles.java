package org.laststory.nativeport;

import java.io.File;
import java.io.OutputStream;
import java.io.BufferedOutputStream;
import java.util.zip.ZipOutputStream;
import java.util.zip.ZipEntry;
import java.util.zip.Deflater;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;

// The runtime reconstructs the disc from fst.bin and opens individual files
// lazily. Detect truncated transfers and invalid paths before swapping copies.
final class GameFiles {
    private GameFiles() {}

    static void writeBuildInputs(File root, OutputStream dest) throws IOException {
        try (ZipOutputStream zip = new ZipOutputStream(new BufferedOutputStream(dest, 65536))) {
            zip.setLevel(Deflater.BEST_SPEED);
            // Fixed allowlist. Never walk the tree or include saves or disc metadata.
            for (String name : new String[]{"sys/main.dol", "files/LastWorld.sel"}) {
                File source = new File(root, name);
                if (!Files.isRegularFile(source.toPath(), java.nio.file.LinkOption.NOFOLLOW_LINKS)
                        || source.length() == 0) throw new IOException("Missing build input " + name);
                zip.putNextEntry(new ZipEntry(name));
                if (Files.copy(source.toPath(), zip) != source.length()) throw new IOException("Short input " + name);
                zip.closeEntry();
            }
        }
    }

    static void verify(File root) throws IOException {
        if (new File(root, "sys/boot.bin").length() < 0x440 ||
                new File(root, "sys/bi2.bin").length() < 0x2000)
            throw new IOException("Incomplete disc header. Choose a complete RVZ or extracted game.");
        File fst = new File(root, "sys/fst.bin");
        if (fst.length() < 12 || fst.length() > 16L * 1024 * 1024)
            throw invalid();
        byte[] bytes = Files.readAllBytes(fst.toPath());
        ByteBuffer table = ByteBuffer.wrap(bytes);
        int count = table.getInt(8);
        if (bytes[0] != 1 || count < 2 || count > bytes.length / 12) throw invalid();
        int names = 12 * count, depth = 0;
        int[] end = new int[49];
        File[] directories = new File[end.length];
        directories[0] = new File(root, "files");
        end[0] = count;
        boolean hasExports = false;
        for (int i = 1; i < count; i++) {
            while (i >= end[depth]) depth--;
            int offset = i * 12;
            int start = names + (table.getInt(offset) & 0xffffff);
            int stop = start;
            while (stop < bytes.length && bytes[stop] != 0 && stop - start <= 255) stop++;
            if (stop >= bytes.length || stop == start || stop - start > 255) throw invalid();
            String name = new String(bytes, start, stop - start, StandardCharsets.ISO_8859_1);
            if (name.equals(".") || name.equals("..") || name.contains("/") || name.contains("\\"))
                throw invalid();
            int value = table.getInt(offset + 8);
            File f = new File(directories[depth], name);
            if (bytes[offset] == 1) {
                if (depth + 1 >= end.length || value <= i || value > end[depth]) throw invalid();
                directories[++depth] = f;
                end[depth] = value;
            } else if (bytes[offset] == 0) {
                if (depth == 0 && name.equals("LastWorld.sel")) hasExports = true;
                if (!f.isFile() || f.length() != Integer.toUnsignedLong(value))
                    throw new IOException("Missing or incomplete file " + name + ". Check your original copy.");
            } else throw invalid();
        }
        if (!hasExports) throw invalid();
    }

    private static IOException invalid() {
        return new IOException("Invalid disc file list (sys/fst.bin). Check your US copy.");
    }
}
