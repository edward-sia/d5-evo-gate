package com.newhaven.gate;

import static org.junit.Assert.*;

import androidx.test.ext.junit.runners.AndroidJUnit4;
import java.security.KeyStore;
import java.security.PrivateKey;
import java.security.Signature;
import java.util.UUID;
import androidx.test.filters.RequiresDevice;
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

    @Test public void keySurvivesReopenAndSignsWithoutPrivateExport() throws Exception {
        var certificate = store.getCertificate(alias);
        byte[] id = AccessProtocol.fingerprint(certificate.getPublicKey());
        byte[] gate = new byte[32];
        var code = AccessProtocol.qr(gate, certificate.getEncoded());
        assertArrayEquals(id, AccessProtocol.parseQR(code, gate).id());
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
