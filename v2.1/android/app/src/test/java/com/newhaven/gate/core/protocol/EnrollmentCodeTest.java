package com.newhaven.gate.core.protocol;

import static com.newhaven.gate.core.domain.Access.*;
import static com.newhaven.gate.core.protocol.AccessProtocol.*;
import static com.newhaven.gate.core.protocol.EnrollmentCode.*;
import static org.junit.Assert.*;

import java.nio.charset.StandardCharsets;
import org.junit.Test;

public class EnrollmentCodeTest extends WireFixture {
    @Test public void invalidRequestsCannotReachApproval() {
        String value = fixture.optString("requestQR");
        assertThrows(IllegalArgumentException.class, () -> parseQR(value, new byte[32]));
        assertThrows(IllegalArgumentException.class, () -> parseQR(value + "=", gate));
        byte[] invalid = enrollment.certificate().clone();
        invalid[invalid.length - 1] ^= 1;
        assertThrows(IllegalArgumentException.class, () -> parseQR(qr(gate, invalid), gate));
        for (String label : new String[]{"", " \t", "x\ny", "🚪".repeat(13), "a\u202eb"})
            assertThrows(IllegalArgumentException.class, () -> grant(id, gate, 7, enrollment, label, ""));
        grant(id, gate, 7, enrollment, "🚪".repeat(12), "é".repeat(12));
    }

    @Test public void publicKeyPinUsesEncodedP256Key() throws Exception {
        var factory = java.security.KeyFactory.getInstance("EC");
        for (var name : new String[]{"gate-public", "other-public"}) {
            var encoded = java.util.Base64.getMimeDecoder().decode(resource(name + ".spki.b64"));
            var key = factory.generatePublic(new java.security.spec.X509EncodedKeySpec(encoded));
            assertEquals(name.equals("gate-public"), resource("gate-pin.hex").equalsIgnoreCase(hex(fingerprint(key))));
        }
    }

    private String resource(String name) throws Exception {
        try (var input = getClass().getResourceAsStream("/" + name)) {
            return new String(input.readAllBytes(), StandardCharsets.UTF_8).trim();
        }
    }
}
