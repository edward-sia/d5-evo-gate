package com.newhaven.gate;

import static org.junit.Assert.*;

import android.content.Context;
import androidx.test.ext.junit.runners.AndroidJUnit4;
import androidx.test.platform.app.InstrumentationRegistry;
import java.security.KeyStore;
import java.security.PrivateKey;
import java.security.Signature;
import java.util.UUID;
import org.junit.Test;
import org.junit.runner.RunWith;

@RunWith(AndroidJUnit4.class)
public class DeviceIdentityTest {
    @Test public void hardwareKeySurvivesReopenAndSignsWithoutPrivateExport() throws Exception {
        Context context = InstrumentationRegistry.getInstrumentation().getTargetContext();
        var first = DeviceIdentity.load(context, false);
        var second = DeviceIdentity.load(context, false);
        assertArrayEquals(first.phoneId, second.phoneId);
        assertArrayEquals(first.phoneId, AccessProtocol.parseQR(second.request, first.gateId).id());

        String scope = "device-" + AccessProtocol.hex(first.gateId);
        String alias = context.getSharedPreferences("keys", Context.MODE_PRIVATE).getString(scope, scope);
        KeyStore store = KeyStore.getInstance("AndroidKeyStore");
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
