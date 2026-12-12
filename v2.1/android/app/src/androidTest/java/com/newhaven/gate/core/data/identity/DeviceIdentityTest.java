package com.newhaven.gate.core.data.identity;

import static org.junit.Assert.*;

import android.content.Context;
import android.content.ContextWrapper;
import android.content.SharedPreferences;
import androidx.test.ext.junit.runners.AndroidJUnit4;
import androidx.test.filters.RequiresDevice;
import androidx.test.platform.app.InstrumentationRegistry;
import com.newhaven.gate.core.protocol.AccessProtocol;
import com.newhaven.gate.core.protocol.EnrollmentCode;
import java.io.File;
import java.nio.file.Files;
import java.security.KeyStore;
import java.security.PrivateKey;
import java.security.Signature;
import java.security.cert.CertificateFactory;
import java.security.cert.X509Certificate;
import java.util.UUID;
import org.junit.After;
import org.junit.Before;
import org.junit.Test;
import org.junit.runner.RunWith;

@RunWith(AndroidJUnit4.class)
public class DeviceIdentityTest {
    private final String alias = "newhaven-test-" + UUID.randomUUID();
    private KeyStore store;

    @Before public void generateDisposableKey() throws Exception {
        store = KeyStore.getInstance("AndroidKeyStore");
        store.load(null);
        DeviceIdentity.generateKey(alias);
    }

    @After public void removeDisposableKey() throws Exception {
        if (store != null && store.containsAlias(alias)) store.deleteEntry(alias);
    }

    @Test @RequiresDevice public void signingKeyIsHardwareBacked() throws Exception {
        PrivateKey key = (PrivateKey) store.getKey(alias, null);
        var info = java.security.KeyFactory.getInstance("EC", "AndroidKeyStore")
                .getKeySpec(key, android.security.keystore.KeyInfo.class);
        assertTrue("Newhaven requires a hardware-backed key", info.isInsideSecureHardware());
    }

    @Test public void selectedKeyReopensAndRebuildsOnlyTheIsolatedPublicExport() throws Exception {
        Context base = InstrumentationRegistry.getInstrumentation().getTargetContext();
        File directory = new File(base.getCacheDir(), alias);
        assertTrue(directory.mkdir());
        File export = new File(directory, "phone.cer");
        Context isolated = new ContextWrapper(base) {
            @Override public File getFilesDir() { return directory; }

            @Override public SharedPreferences getSharedPreferences(String name, int mode) {
                assertEquals("keys", name);
                return base.getSharedPreferences(alias, mode);
            }
        };
        try {
            X509Certificate gate;
            try (var input = isolated.getAssets().open("gate.der")) {
                gate = (X509Certificate) CertificateFactory.getInstance("X.509").generateCertificate(input);
            }
            String scope = KeySelection.scope(AccessProtocol.fingerprint(gate.getPublicKey()));
            SharedPreferences keys = isolated.getSharedPreferences("keys", Context.MODE_PRIVATE);
            assertTrue(keys.edit().putString(scope, alias).commit());
            var phone = (X509Certificate) store.getCertificate(alias);
            PrivateKey key = (PrivateKey) store.getKey(alias, null);
            var info = java.security.KeyFactory.getInstance("EC", "AndroidKeyStore")
                    .getKeySpec(key, android.security.keystore.KeyInfo.class);
            for (int i = 0; i < 2; i++) {
                if (info.isInsideSecureHardware()) {
                    var loaded = DeviceIdentity.load(isolated, false);
                    assertArrayEquals(AccessProtocol.fingerprint(phone.getPublicKey()), loaded.phoneId());
                    assertArrayEquals(phone.getEncoded(), EnrollmentCode.parseQR(loaded.request(), loaded.gateId()).certificate());
                } else {
                    try {
                        DeviceIdentity.load(isolated, false);
                        fail("Software key was accepted");
                    } catch (java.security.GeneralSecurityException expected) {
                        assertEquals("Hardware-backed Android Keystore required.", expected.getMessage());
                    }
                    assertFalse(export.exists());
                    KeySelection.open(new KeySelection.Store<X509Certificate>() {
                        public String selected(String name) { return keys.getString(name, null); }
                        public boolean contains(String name) throws Exception { return store.containsAlias(name); }
                        public void generate(String name) { fail(); }
                        public void delete(String name) { fail(); }
                        public boolean select(String scope, String name) { throw new AssertionError(); }
                        public X509Certificate load(String name) throws Exception {
                            return (X509Certificate) store.getCertificate(name);
                        }
                        public void exportCertificate(X509Certificate cert) throws Exception {
                            DeviceIdentity.writeCertificate(isolated, cert);
                        }
                    }, scope, false);
                }
                assertArrayEquals(phone.getEncoded(), Files.readAllBytes(export.toPath()));
                assertTrue(export.delete());
                store.load(null);
            }
        } finally {
            base.deleteSharedPreferences(alias);
            export.delete();
            directory.delete();
        }
    }

    @Test public void keySurvivesReopenAndSignsWithoutPrivateExport() throws Exception {
        var certificate = store.getCertificate(alias);
        byte[] id = AccessProtocol.fingerprint(certificate.getPublicKey());
        byte[] gate = new byte[32];
        var code = EnrollmentCode.qr(gate, certificate.getEncoded());
        assertArrayEquals(id, EnrollmentCode.parseQR(code, gate).id());
        store.load(null);
        PrivateKey key = (PrivateKey) store.getKey(alias, null);
        assertNull(key.getEncoded());
        byte[] challenge = UUID.randomUUID().toString().getBytes(java.nio.charset.StandardCharsets.US_ASCII);
        Signature proof = Signature.getInstance("SHA256withECDSA");
        proof.initSign(key);
        proof.update(challenge);
        byte[] signature = proof.sign();
        proof.initVerify(store.getCertificate(alias));
        proof.update(challenge);
        assertTrue(proof.verify(signature));
    }
}
