package com.newhaven.gate;

import static com.newhaven.gate.AccessProtocol.*;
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

    @Test public void savedRequestCanBeDecodedAtMessagingSize() throws Exception {
        String text = fixture.optString("requestQR");
        var matrix = RequestCode.encode(text);
        int width = 512;
        int[] pixels = new int[width * width];
        for (int y = 0; y < width; y++)
            for (int x = 0; x < width; x++)
                pixels[y * width + x] = matrix.get(x * 2, y * 2) ? 0xff000000 : 0xffffffff;
        assertEquals(text, RequestCode.decode(width, width, pixels));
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
