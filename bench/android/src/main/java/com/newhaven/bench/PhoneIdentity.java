package com.newhaven.bench;

import android.content.Context;
import android.security.keystore.KeyGenParameterSpec;
import android.security.keystore.KeyInfo;
import android.security.keystore.KeyProperties;
import android.util.Base64;
import java.io.InputStream;
import java.security.KeyFactory;
import java.security.KeyPairGenerator;
import java.security.KeyStore;
import java.security.MessageDigest;
import java.security.PrivateKey;
import java.security.cert.CertificateFactory;
import java.security.cert.X509Certificate;
import java.security.spec.ECGenParameterSpec;
import javax.security.auth.x500.X500Principal;

final class PhoneIdentity {
    private static final String ALIAS = "gate-bench-v1";
    private final PrivateKey key;
    private final X509Certificate phone, root, gate;
    final String fingerprint, pem, storage;

    PhoneIdentity(Context context) throws Exception {
        KeyStore store = KeyStore.getInstance("AndroidKeyStore");
        store.load(null);
        if (!store.containsAlias(ALIAS)) {
            KeyPairGenerator generator = KeyPairGenerator.getInstance("EC", "AndroidKeyStore");
            generator.initialize(new KeyGenParameterSpec.Builder(ALIAS,
                    KeyProperties.PURPOSE_SIGN | KeyProperties.PURPOSE_VERIFY)
                    .setAlgorithmParameterSpec(new ECGenParameterSpec("secp256r1"))
                    .setCertificateSubject(new X500Principal("CN=D5 Bench Android"))
                    .setDigests(KeyProperties.DIGEST_SHA256, KeyProperties.DIGEST_NONE)
                    .build());
            generator.generateKeyPair();
        }
        key = (PrivateKey) store.getKey(ALIAS, null);
        KeyInfo info = KeyFactory.getInstance("EC", "AndroidKeyStore").getKeySpec(key, KeyInfo.class);
        if (!info.isInsideSecureHardware()) throw new IllegalStateException("Hardware-backed Android Keystore required");
        storage = "Hardware-backed Android Keystore";
        phone = (X509Certificate) store.getCertificate(ALIAS);
        phone.verify(phone.getPublicKey());
        phone.checkValidity();
        root = certificate(context, "root.der");
        gate = certificate(context, "gate.der");
        byte[] der = phone.getEncoded();
        try (var file = context.openFileOutput("android.cer", Context.MODE_PRIVATE)) { file.write(der); }
        pem = "-----BEGIN CERTIFICATE-----\n" + Base64.encodeToString(der, Base64.DEFAULT)
                + "-----END CERTIFICATE-----\n";
        StringBuilder hex = new StringBuilder();
        for (byte b : MessageDigest.getInstance("SHA-256").digest(phone.getPublicKey().getEncoded()))
            hex.append(String.format("%02x", b));
        fingerprint = hex.toString();
    }

    private static X509Certificate certificate(Context context, String name) throws Exception {
        try (InputStream input = context.getAssets().open(name)) {
            return (X509Certificate) CertificateFactory.getInstance("X.509").generateCertificate(input);
        }
    }

    ProbeTLS session(boolean wrongPin) throws Exception { return new ProbeTLS(key, phone, root, gate, wrongPin); }
}
