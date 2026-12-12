package com.newhaven.gate.core.protocol;

import static com.newhaven.gate.core.domain.Access.*;

import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;
import java.security.AlgorithmParameters;
import java.security.GeneralSecurityException;
import java.security.MessageDigest;
import java.security.PublicKey;
import java.security.interfaces.ECPublicKey;
import java.security.spec.ECGenParameterSpec;
import java.security.spec.ECParameterSpec;
import java.util.UUID;

public final class AccessProtocol {
    static final int VERSION = 3;
    public static final int MAX_BODY = 4096;

    public static byte[] encode(Request request) {
        byte enabled = (byte) (request.desiredEnabled() ? 1 : 0);
        byte[] payload = switch (request.operation()) {
            case STATUS -> new byte[0];
            case PED -> ByteBuffer.allocate(8).putLong(request.token()).array();
            case LIST -> ByteBuffer.allocate(2).putShort((short) request.cursor()).array();
            case GRANT -> grantPayload(request.grant());
            case DELETE -> request.target();
            case SET_ENABLED -> ByteBuffer.allocate(33).put(request.target()).put(enabled).array();
            case SET_LEGACY -> new byte[]{enabled};
            default -> throw new IllegalArgumentException("Invalid access message.");
        };
        int size = 54 + payload.length;
        check(size <= MAX_BODY);
        UUID id = request.id();
        return ByteBuffer.allocate(size + 2).putShort((short) size).put((byte) VERSION).put((byte) request.operation())
                .putLong(id.getMostSignificantBits()).putLong(id.getLeastSignificantBits())
                .putInt((int) request.revision()).put(request.gateId()).put(payload).array();
    }

    private static byte[] grantPayload(Grant grant) {
        byte[] cert = grant.certificate();
        byte[] name = grant.label().getBytes(StandardCharsets.UTF_8);
        byte[] home = grant.unit().getBytes(StandardCharsets.UTF_8);
        return ByteBuffer.allocate(4 + cert.length + name.length + home.length)
                .putShort((short) cert.length).put(cert).put((byte) name.length).put(name)
                .put((byte) home.length).put(home).array();
    }

    public static byte[] fingerprint(PublicKey key) throws GeneralSecurityException {
        AlgorithmParameters params = AlgorithmParameters.getInstance("EC");
        params.init(new ECGenParameterSpec("secp256r1"));
        ECParameterSpec p256 = params.getParameterSpec(ECParameterSpec.class);
        if (!(key instanceof ECPublicKey ec) || !ec.getParams().getCurve().equals(p256.getCurve())
                || !ec.getParams().getGenerator().equals(p256.getGenerator())
                || !ec.getParams().getOrder().equals(p256.getOrder()) || ec.getParams().getCofactor() != 1)
            throw new GeneralSecurityException("Expected a P-256 public key.");
        return MessageDigest.getInstance("SHA-256").digest(key.getEncoded());
    }

    static void check(boolean valid) {
        if (!valid) throw new IllegalArgumentException("Invalid access message.");
    }

    private AccessProtocol() {}
}
