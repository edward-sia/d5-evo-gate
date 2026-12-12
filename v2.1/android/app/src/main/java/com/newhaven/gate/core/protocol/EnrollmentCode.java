package com.newhaven.gate.core.protocol;

import static com.newhaven.gate.core.domain.Access.*;
import static com.newhaven.gate.core.protocol.AccessProtocol.*;

import java.io.ByteArrayInputStream;
import java.nio.ByteBuffer;
import java.security.GeneralSecurityException;
import java.security.MessageDigest;
import java.security.cert.CertificateFactory;
import java.security.cert.X509Certificate;
import java.util.Arrays;
import java.util.Base64;

public final class EnrollmentCode {
    private static final String PREFIX = "D5V2.";

    public static String qr(byte[] gate, byte[] certificate) {
        check(gate.length == 32 && certificate.length > 0 && certificate.length <= MAX_CERT);
        byte[] payload = ByteBuffer.allocate(32 + certificate.length).put(gate).put(certificate).array();
        return PREFIX + Base64.getUrlEncoder().withoutPadding().encodeToString(payload);
    }

    public static Enrollment parseQR(String value, byte[] gate) {
        if (value == null || value.length() > 1072 || !value.startsWith(PREFIX))
            throw new IllegalArgumentException("Select a Newhaven access request image.");
        try {
            byte[] bytes = Base64.getUrlDecoder().decode(value.substring(PREFIX.length()));
            check(bytes.length > 32 && bytes.length <= 32 + MAX_CERT);
            if (!MessageDigest.isEqual(Arrays.copyOf(bytes, 32), gate))
                throw new IllegalArgumentException("This request belongs to a different gate.");
            byte[] der = Arrays.copyOfRange(bytes, 32, bytes.length);
            check(qr(gate, der).equals(value));
            X509Certificate cert = (X509Certificate) CertificateFactory.getInstance("X.509")
                    .generateCertificate(new ByteArrayInputStream(der));
            check(Arrays.equals(cert.getEncoded(), der) && cert.getBasicConstraints() < 0 &&
                    cert.getSubjectX500Principal().equals(cert.getIssuerX500Principal()));
            byte[] id = fingerprint(cert.getPublicKey());
            cert.checkValidity();
            cert.verify(cert.getPublicKey());
            return new Enrollment(der, id);
        } catch (GeneralSecurityException error) {
            throw new IllegalArgumentException("Invalid or expired phone certificate. Ask for a fresh request.", error);
        }
    }

    private EnrollmentCode() {}
}
