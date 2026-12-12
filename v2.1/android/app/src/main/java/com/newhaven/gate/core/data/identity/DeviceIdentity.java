package com.newhaven.gate.core.data.identity;

import android.content.Context;
import android.content.SharedPreferences;
import android.security.keystore.KeyGenParameterSpec;
import android.security.keystore.KeyInfo;
import android.security.keystore.KeyProperties;
import android.util.AtomicFile;
import com.newhaven.gate.core.data.transport.AccessTLS;
import com.newhaven.gate.core.domain.Access;
import com.newhaven.gate.core.protocol.AccessProtocol;
import com.newhaven.gate.core.protocol.EnrollmentCode;
import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.security.GeneralSecurityException;
import java.security.KeyFactory;
import java.security.KeyPairGenerator;
import java.security.KeyStore;
import java.security.PrivateKey;
import java.security.cert.CertificateFactory;
import java.security.cert.X509Certificate;
import java.security.spec.ECGenParameterSpec;
import javax.security.auth.x500.X500Principal;

public final class DeviceIdentity {
    private final PrivateKey key;
    private final X509Certificate phone, root, gate;
    private final String hostname;
    private final byte[] gateId, phoneId;
    private final String request;

    public byte[] gateId() { return gateId.clone(); }
    public byte[] phoneId() { return phoneId.clone(); }
    public String request() { return request; }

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
        request = EnrollmentCode.qr(gateId, phone.getEncoded());
    }

    public static synchronized DeviceIdentity load(Context context, boolean replace) throws Exception {
        KeyStore store = KeyStore.getInstance("AndroidKeyStore");
        store.load(null);
        X509Certificate gate = certificate(context, "gate.der");
        String scope = KeySelection.scope(AccessProtocol.fingerprint(gate.getPublicKey()));
        SharedPreferences keys = context.getSharedPreferences("keys", Context.MODE_PRIVATE);
        return KeySelection.open(new AndroidKeys(context, store, gate, keys), scope, replace);
    }

    private record AndroidKeys(Context context, KeyStore store, X509Certificate gate, SharedPreferences keys)
            implements KeySelection.Store<DeviceIdentity> {
        public String selected(String scope) { return keys().getString(scope, scope); }
        public boolean contains(String alias) throws Exception { return store.containsAlias(alias); }
        public void delete(String alias) throws Exception { store.deleteEntry(alias); }
        public boolean select(String scope, String alias) { return keys().edit().putString(scope, alias).commit(); }

        public DeviceIdentity load(String alias) throws Exception {
            return new DeviceIdentity(context, store, alias, gate);
        }

        public void generate(String alias) throws Exception { generateKey(alias); }

        public void exportCertificate(DeviceIdentity identity) throws Exception {
            writeCertificate(context, identity.phone);
        }
    }

    static void writeCertificate(Context context, X509Certificate phone) throws Exception {
        AtomicFile file = new AtomicFile(new File(context.getFilesDir(), "phone.cer"));
        FileOutputStream output = file.startWrite();
        try {
            output.write(phone.getEncoded());
            file.finishWrite(output);
        } catch (Exception error) {
            file.failWrite(output);
            throw error;
        }
    }

    static void generateKey(String alias) throws Exception {
        KeyPairGenerator generator = KeyPairGenerator.getInstance("EC", "AndroidKeyStore");
        generator.initialize(new KeyGenParameterSpec.Builder(alias,
                KeyProperties.PURPOSE_SIGN | KeyProperties.PURPOSE_VERIFY)
                .setAlgorithmParameterSpec(new ECGenParameterSpec("secp256r1"))
                .setCertificateSubject(new X500Principal("CN=Newhaven Android"))
                .setDigests(KeyProperties.DIGEST_SHA256, KeyProperties.DIGEST_NONE)
                .build());
        generator.generateKeyPair();
    }

    public String scope() { return KeySelection.preferences(gateId, phoneId); }

    public AccessTLS connect(Access.Request request) throws Exception {
        return new AccessTLS(key, phone, root, gate, hostname, request);
    }

    private static X509Certificate certificate(Context context, String name) throws Exception {
        try (InputStream input = context.getAssets().open(name)) {
            return (X509Certificate) CertificateFactory.getInstance("X.509").generateCertificate(input);
        }
    }
}
