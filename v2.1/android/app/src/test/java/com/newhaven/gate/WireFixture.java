package com.newhaven.gate;

import static com.newhaven.gate.AccessProtocol.*;
import static org.junit.Assert.*;

import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;
import java.util.UUID;
import org.json.JSONObject;
import org.junit.Before;

public abstract class WireFixture {
    JSONObject fixture;
    byte[] gate, phone;
    UUID id;
    Enrollment enrollment;

    byte[] bytes(String field) {
        return java.util.HexFormat.of().parseHex(fixture.optString(field));
    }

    @Before public void vectors() throws Exception {
        try (var input = getClass().getResourceAsStream("/wire.json")) {
            fixture = new JSONObject(new String(input.readAllBytes(), StandardCharsets.UTF_8));
        }
        gate = bytes("gateId");
        phone = bytes("phoneId");
        ByteBuffer request = ByteBuffer.wrap(bytes("requestId"));
        id = new UUID(request.getLong(), request.getLong());
        enrollment = parseQR(fixture.optString("requestQR"), gate);
    }
}
