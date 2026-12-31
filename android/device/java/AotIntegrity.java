// SPDX-License-Identifier: GPL-3.0-only
// Android 0.44, 2026-12-29.
package org.laststory.nativeport;

import java.io.File;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.channels.FileChannel;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.LinkOption;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import java.nio.file.StandardOpenOption;
import java.security.GeneralSecurityException;
import java.security.MessageDigest;
import java.security.ProviderException;
import javax.crypto.Mac;
import javax.crypto.SecretKey;

/** Authenticate a locally compiled ARM64 library before the game process loads it. */
final class AotIntegrity {
    // The installed image name also identifies the HMAC format in previous previews.
    static final String IMAGE = "tls-wiikit26.so";
    private static final String TAG = IMAGE + ".mac";

    private AotIntegrity() {}

    private static ByteBuffer mapped(File root) throws IOException {
        Path image = root.toPath().resolve(IMAGE);
        if (!Files.isRegularFile(image, LinkOption.NOFOLLOW_LINKS)) return null;
        try (FileChannel file = FileChannel.open(image, StandardOpenOption.READ, LinkOption.NOFOLLOW_LINKS)) {
            long length = file.size();
            if (length < (16L << 20) || length > (128L << 20)) return null;
            ByteBuffer bytes = file.map(FileChannel.MapMode.READ_ONLY, 0, length);
            if (bytes.getInt(0) != 0x7f454c46 || bytes.get(4) != 2 || bytes.get(5) != 1) return null;
            bytes.order(ByteOrder.LITTLE_ENDIAN);
            // ET_DYN, EM_AARCH64
            return bytes.getShort(16) == 3 && bytes.getShort(18) == 183 ? bytes : null;
        }
    }

    // Keep the same domain separator and digest as the original on-device compiler.
    private static byte[] tag(ByteBuffer bytes, boolean create) throws IOException {
        try {
            SecretKey key = AotKey.get(create);
            if (key == null) return null;
            MessageDigest digest = MessageDigest.getInstance("SHA-256");
            digest.update(bytes);
            Mac mac = Mac.getInstance("HmacSHA256");
            mac.init(key);
            mac.update(IMAGE.getBytes(StandardCharsets.US_ASCII));
            return mac.doFinal(digest.digest());
        } catch (GeneralSecurityException | ProviderException unavailable) {
            throw new IOException("Android Keystore is unavailable. Unlock the device and retry.", unavailable);
        }
    }

    /** Quick launcher check only. Always call valid() before loading the library. */
    static boolean present(File game) {
        File image = new File(game, IMAGE);
        File mac = new File(game, TAG);
        return Files.isRegularFile(image.toPath(), LinkOption.NOFOLLOW_LINKS) && image.length() > 0
                && Files.isRegularFile(mac.toPath(), LinkOption.NOFOLLOW_LINKS) && mac.length() == 32;
    }

    static boolean valid(File game) throws IOException {
        if (!present(game)) return false;
        ByteBuffer image = mapped(game);
        if (image == null) return false;
        byte[] actual = tag(image, false);
        return actual != null && MessageDigest.isEqual(actual, Files.readAllBytes(game.toPath().resolve(TAG)));
    }

    /** Called only on fresh linker output in the private build directory. */
    static void sealOutput(File root) throws IOException {
        ByteBuffer image = mapped(root);
        if (image == null) throw new IOException("WiiKit did not produce a valid ARM64 library.");
        byte[] value = tag(image, true);
        if (value == null || value.length != 32) throw new IOException("Cannot authenticate ARM64 code.");
        Path temp = Files.createTempFile(root.toPath(), ".arm64-", ".tmp");
        try {
            Files.write(temp, value);
            Files.move(temp, root.toPath().resolve(TAG),
                    StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING);
        } finally {
            Files.deleteIfExists(temp);
        }
    }
}
