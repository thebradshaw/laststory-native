package org.laststory.nativeport;

import java.io.File;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.LinkOption;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import java.util.Arrays;

/** A cache revision only. AotIntegrity still authenticates every library before loading. */
final class RuntimeStamp {
    static final String NAME = "wiikit-runtime.id";
    private static final byte[] EXPECTED = BuildVariant.RUNTIME.getBytes(StandardCharsets.US_ASCII);

    private RuntimeStamp() {}

    static boolean current(File root) {
        Path file = root.toPath().resolve(NAME);
        try {
            return Files.isRegularFile(file, LinkOption.NOFOLLOW_LINKS) && Files.size(file) == EXPECTED.length
                    && Arrays.equals(Files.readAllBytes(file), EXPECTED);
        } catch (IOException missing) {
            return false;
        }
    }

    static void record(File root) throws IOException {
        if (current(root)) return;
        Path temp = Files.createTempFile(root.toPath(), ".runtime-", ".tmp");
        try {
            Files.write(temp, EXPECTED);
            Files.move(temp, root.toPath().resolve(NAME),
                    StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING);
        } finally {
            Files.deleteIfExists(temp);
        }
    }
}
