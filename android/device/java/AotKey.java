// SPDX-License-Identifier: GPL-3.0-only
// Android 0.44, 2026-12-29.
package org.laststory.nativeport;

import android.security.keystore.KeyGenParameterSpec;
import android.security.keystore.KeyProperties;

import java.io.IOException;
import java.security.GeneralSecurityException;
import java.security.Key;
import java.security.KeyStore;
import javax.crypto.KeyGenerator;
import javax.crypto.SecretKey;

/** The per-install library and object cache key stays inside Android Keystore. */
final class AotKey {
    private static final String STORE = "AndroidKeyStore";
    private static final String ALIAS = "tls-native-cache";

    private AotKey() {}

    static synchronized SecretKey get(boolean create) throws IOException, GeneralSecurityException {
        KeyStore store = KeyStore.getInstance(STORE);
        store.load(null);
        Key existing = store.getKey(ALIAS, null);
        if (existing != null && !(existing instanceof SecretKey))
            throw new GeneralSecurityException("Unexpected cache key type.");
        if (existing != null || !create) return (SecretKey) existing;
        KeyGenerator generator = KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_HMAC_SHA256, STORE);
        generator.init(new KeyGenParameterSpec.Builder(ALIAS, KeyProperties.PURPOSE_SIGN)
                .setKeySize(256).setDigests(KeyProperties.DIGEST_SHA256).build());
        return generator.generateKey();
    }
}
