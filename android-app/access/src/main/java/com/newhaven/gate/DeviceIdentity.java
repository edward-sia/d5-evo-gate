package com.newhaven.gate;

import android.content.Context;
import android.content.SharedPreferences;
import android.security.keystore.KeyGenParameterSpec;
import android.security.keystore.KeyInfo;
import android.security.keystore.KeyProperties;
import android.util.AtomicFile;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.security.GeneralSecurityException;
import java.security.KeyFactory;
import java.security.KeyPairGenerator;
import java.security.KeyStore;
import java.security.PrivateKey;
import java.security.cert.CertificateFactory;
import java.security.cert.X509Certificate;
import java.security.spec.ECGenParameterSpec;
import java.util.UUID;
import javax.security.auth.x500.X500Principal;

final class DeviceIdentity {
    private final PrivateKey key;
    private final X509Certificate phone, root, gate;
    private final String hostname;
    final byte[] gateId, phoneId;
    final String request;

    private DeviceIdentity(Context context, KeyStore store, String alias, X509Certificate gate) throws Exception {
        this.gate = gate;
        gateId = AccessProtocol.fingerprint(gate.getPublicKey());
        root = certificate(context, "root.der");
        try (var reader = new java.io.BufferedReader(new java.io.InputStreamReader(
                context.getAssets().open("server-name.txt"), java.nio.charset.StandardCharsets.UTF_8))) {
            hostname = reader.readLine().trim();
        }
        key = (PrivateKey) store.getKey(alias, null);
        KeyInfo info = KeyFactory.getInstance("EC", "AndroidKeyStore").getKeySpec(key, KeyInfo.class);
        if (!info.isInsideSecureHardware()) throw new GeneralSecurityException("Hardware-backed Android Keystore required.");
        phone = (X509Certificate) store.getCertificate(alias);
        phone.checkValidity();
        phone.verify(phone.getPublicKey());
        phoneId = AccessProtocol.fingerprint(phone.getPublicKey());
        request = AccessProtocol.qr(gateId, phone.getEncoded());
    }

    static synchronized DeviceIdentity load(Context context, boolean replace) throws Exception {
        KeyStore store = KeyStore.getInstance("AndroidKeyStore");
        store.load(null);
        X509Certificate gate = certificate(context, "gate.der");
        String scope = "device-" + AccessProtocol.hex(AccessProtocol.fingerprint(gate.getPublicKey()));
        SharedPreferences prefs = context.getSharedPreferences("keys", Context.MODE_PRIVATE);
        String previous = prefs.getString(scope, scope);
        String alias = replace ? scope + "-" + UUID.randomUUID() : previous;
        if (!store.containsAlias(alias)) {
            KeyPairGenerator generator = KeyPairGenerator.getInstance("EC", "AndroidKeyStore");
            generator.initialize(new KeyGenParameterSpec.Builder(alias,
                    KeyProperties.PURPOSE_SIGN | KeyProperties.PURPOSE_VERIFY)
                    .setAlgorithmParameterSpec(new ECGenParameterSpec("secp256r1"))
                    .setCertificateSubject(new X500Principal("CN=Newhaven Android"))
                    .setDigests(KeyProperties.DIGEST_SHA256, KeyProperties.DIGEST_NONE)
                    .build());
            generator.generateKeyPair();
        }
        DeviceIdentity identity = new DeviceIdentity(context, store, alias, gate);
        if (replace && !prefs.edit().putString(scope, alias).commit()) {
            store.deleteEntry(alias);
            throw new IOException("Could not save this phone's key selection.");
        }
        if (replace && store.containsAlias(previous)) store.deleteEntry(previous);
        // Public-only USB owner setup export. Rebuild it on every launch after any interrupted write.
        AtomicFile file = new AtomicFile(new File(context.getFilesDir(), "phone.cer"));
        FileOutputStream output = file.startWrite();
        try {
            output.write(identity.phone.getEncoded());
            file.finishWrite(output);
        } catch (Exception error) {
            file.failWrite(output);
            throw error;
        }
        return identity;
    }

    String scope() { return AccessProtocol.hex(gateId) + "-" + AccessProtocol.hex(phoneId); }

    AccessTLS connect(AccessProtocol.Request request) throws Exception {
        return new AccessTLS(key, phone, root, gate, hostname, request);
    }

    private static X509Certificate certificate(Context context, String name) throws Exception {
        try (InputStream input = context.getAssets().open(name)) {
            return (X509Certificate) CertificateFactory.getInstance("X.509").generateCertificate(input);
        }
    }
}
