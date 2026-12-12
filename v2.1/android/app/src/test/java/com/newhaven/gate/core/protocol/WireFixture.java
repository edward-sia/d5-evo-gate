package com.newhaven.gate.core.protocol;

import static com.newhaven.gate.core.domain.Access.*;
import static com.newhaven.gate.core.protocol.EnrollmentCode.*;

import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;
import java.util.UUID;
import org.json.JSONObject;
import org.junit.Before;

public abstract class WireFixture {
    protected JSONObject fixture;
    protected byte[] gate, phone;
    protected UUID id;
    protected Enrollment enrollment;

    protected byte[] bytes(String field) {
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
