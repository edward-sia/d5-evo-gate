package com.newhaven.gate;

import java.io.ByteArrayInputStream;
import java.nio.BufferUnderflowException;
import java.nio.ByteBuffer;
import java.nio.charset.CharacterCodingException;
import java.nio.charset.StandardCharsets;
import java.security.AlgorithmParameters;
import java.security.GeneralSecurityException;
import java.security.MessageDigest;
import java.security.PublicKey;
import java.security.cert.CertificateFactory;
import java.security.cert.X509Certificate;
import java.security.interfaces.ECPublicKey;
import java.security.spec.ECGenParameterSpec;
import java.security.spec.ECParameterSpec;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Base64;
import java.util.Collections;
import java.util.List;
import java.util.UUID;

// The controller authenticates every operation. Roles in responses only select UI.
final class AccessProtocol {
    static final int VERSION = 3, MAX_TENANTS = 16;
    static final int STATUS = 1, LIST = 2, GRANT = 3, DELETE = 4, PED = 5, SET_ENABLED = 6, SET_LEGACY = 7;
    static final int NONE = 0, TENANT = 1, OWNER = 2, DISABLED = 3;
    static final int OK = 0, DENIED = 1, STALE = 2, INVALID = 3, FULL = 4,
            REVOKED = 5, BUSY = 6, STORAGE = 7, CONFLICT = 8;
    static final int END = 65535;
    static final int MAX_BODY = 4096;
    private static final int MAX_CERT = 768;
    private static final String PREFIX = "D5V2.";

    record Device(byte[] id, boolean enabled, long generation, String label, String unit) {}
    record Enrollment(byte[] certificate, byte[] id) {}
    record Reply(long revision, int result, int role, int flags, long token, int next, List<Device> devices) {
        boolean grace() { return (flags & 1) != 0; }
        boolean legacyAvailable() { return role == OWNER && (flags & 2) != 0; }
    }

    record Request(int operation, UUID id, long revision, int cursor, byte[] target, byte[] bytes) {
        boolean changesAccess() { return operation == GRANT || operation == DELETE || operation == SET_ENABLED || operation == SET_LEGACY; }
        boolean needsReceipt() { return changesAccess() || operation == PED; }
        boolean desiredEnabled() {
            return operation == GRANT || ((operation == SET_ENABLED || operation == SET_LEGACY) &&
                    bytes[bytes.length - 1] == 1);
        }

        Reply decode(byte[] frame) {
            try {
                ByteBuffer in = ByteBuffer.wrap(frame);
                check(frame.length <= MAX_BODY + 2 && unsignedShort(in) == frame.length - 2);
                if (unsigned(in) != VERSION) throw new IllegalArgumentException("Update required");
                check(unsigned(in) == operation);
                check(new UUID(in.getLong(), in.getLong()).equals(id));
                long current = Integer.toUnsignedLong(in.getInt());
                int result = unsigned(in), role = unsigned(in), flags = unsigned(in);
                check(result <= CONFLICT && role <= DISABLED && flags <= 3);
                check((flags & 2) == 0 || role == OWNER);
                long token = in.getLong();
                int next = END;
                List<Device> devices = new ArrayList<>();
                if (result == OK) {
                    check(current != 0 && role != NONE);
                    if (role == DISABLED) check(operation == STATUS && token == 0);
                    else check(validToken(token) && (token >>> 32) <= current);
                    if (changesAccess() || operation == LIST) check(role == OWNER);
                    if (operation == PED) {
                        long previous = ByteBuffer.wrap(bytes).getLong(56);
                        check(token == previous + 1 && (token >>> 32) == (previous >>> 32));
                    }
                    if (changesAccess()) {
                        boolean canBeUnchanged = operation == SET_ENABLED || operation == SET_LEGACY;
                        check(current == revision + 1 || (canBeUnchanged && current == revision));
                    }
                    if (operation == GRANT) check(MessageDigest.isEqual(target, read(in, 32)));
                    if (operation == LIST) {
                        check(revision == 0 || revision == current);
                        next = unsignedShort(in);
                        int count = unsigned(in);
                        check(count <= 4 && cursor + count <= MAX_TENANTS);
                        check(next == END || (count > 0 && next == cursor + count && next < MAX_TENANTS));
                        check(cursor == 0 || count > 0);
                        for (int i = 0; i < count; i++) {
                            byte[] key = read(in, 32);
                            int enabled = unsigned(in);
                            long generation = Integer.toUnsignedLong(in.getInt());
                            check(!Arrays.equals(key, new byte[32]) && enabled <= 1 && generation > 0 && generation <= current);
                            devices.add(new Device(key, enabled == 1, generation, readText(in, 48, true), readText(in, 24, false)));
                        }
                    }
                } else check(token == 0);
                check(!in.hasRemaining());
                return new Reply(current, result, role, flags, token, next, Collections.unmodifiableList(devices));
            } catch (BufferUnderflowException | CharacterCodingException error) {
                throw new IllegalArgumentException("Invalid gate reply.", error);
            }
        }
    }

    private static boolean validToken(long token) {
        return (token >>> 32) != 0 && (int) token != 0;
    }

    static Request status(UUID id, byte[] gate) {
        return request(STATUS, id, gate, 0, 0, null, new byte[0]);
    }

    static Request ped(UUID id, byte[] gate, long token) {
        check(validToken(token));
        return request(PED, id, gate, 0, 0, null, ByteBuffer.allocate(8).putLong(token).array());
    }

    static Request list(UUID id, byte[] gate, long revision, int cursor) {
        check(cursor >= 0 && cursor < MAX_TENANTS && ((cursor == 0) == (revision == 0)));
        return request(LIST, id, gate, revision, cursor, null, ByteBuffer.allocate(2).putShort((short) cursor).array());
    }

    static Request grant(UUID id, byte[] gate, long revision, Enrollment phone, String label, String unit) {
        check(revision > 0);
        byte[] cert = phone.certificate();
        check(cert.length > 0 && cert.length <= MAX_CERT && phone.id().length == 32);
        byte[] name = text(trimSpaces(label), 48, true);
        byte[] home = text(trimSpaces(unit), 24, false);
        byte[] payload = ByteBuffer.allocate(4 + cert.length + name.length + home.length)
                .putShort((short) cert.length).put(cert).put((byte) name.length).put(name)
                .put((byte) home.length).put(home).array();
        return request(GRANT, id, gate, revision, 0, phone.id(), payload);
    }

    static Request delete(UUID id, byte[] gate, long revision, byte[] target) {
        check(revision > 0 && target.length == 32);
        return request(DELETE, id, gate, revision, 0, target, target);
    }

    static Request setEnabled(UUID id, byte[] gate, long revision, byte[] target, boolean enabled) {
        check(revision > 0 && target.length == 32);
        byte[] payload = ByteBuffer.allocate(33).put(target).put((byte) (enabled ? 1 : 0)).array();
        return request(SET_ENABLED, id, gate, revision, 0, target, payload);
    }

    static Request setLegacy(UUID id, byte[] gate, long revision, boolean enabled) {
        check(revision > 0);
        return request(SET_LEGACY, id, gate, revision, 0, null, new byte[]{(byte) (enabled ? 1 : 0)});
    }

    private static Request request(int op, UUID id, byte[] gate, long revision, int cursor, byte[] target, byte[] payload) {
        check(gate.length == 32 && revision >= 0 && revision <= 0xffffffffL);
        int size = 54 + payload.length;
        check(size <= MAX_BODY);
        byte[] bytes = ByteBuffer.allocate(size + 2).putShort((short) size).put((byte) VERSION).put((byte) op)
                .putLong(id.getMostSignificantBits()).putLong(id.getLeastSignificantBits())
                .putInt((int) revision).put(gate).put(payload).array();
        return new Request(op, id, revision, cursor, target, bytes);
    }

    static byte[] fingerprint(PublicKey key) throws GeneralSecurityException {
        AlgorithmParameters params = AlgorithmParameters.getInstance("EC");
        params.init(new ECGenParameterSpec("secp256r1"));
        ECParameterSpec p256 = params.getParameterSpec(ECParameterSpec.class);
        if (!(key instanceof ECPublicKey ec) || !ec.getParams().getCurve().equals(p256.getCurve())
                || !ec.getParams().getGenerator().equals(p256.getGenerator())
                || !ec.getParams().getOrder().equals(p256.getOrder()) || ec.getParams().getCofactor() != 1)
            throw new GeneralSecurityException("Expected a P-256 public key.");
        return MessageDigest.getInstance("SHA-256").digest(key.getEncoded());
    }

    static String requestID(byte[] id) { return hex(id).substring(0, 12); }

    static String hex(byte[] bytes) {
        String digits = "0123456789ABCDEF";
        StringBuilder result = new StringBuilder(bytes.length * 2);
        for (byte b : bytes) result.append(digits.charAt((b & 255) >> 4)).append(digits.charAt(b & 15));
        return result.toString();
    }

    static String qr(byte[] gate, byte[] certificate) {
        check(gate.length == 32 && certificate.length > 0 && certificate.length <= MAX_CERT);
        byte[] payload = ByteBuffer.allocate(32 + certificate.length).put(gate).put(certificate).array();
        return PREFIX + Base64.getUrlEncoder().withoutPadding().encodeToString(payload);
    }

    static Enrollment parseQR(String value, byte[] gate) {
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

    private static String trimSpaces(String value) {
        int start = 0, end = value.length();
        while (start < end && value.charAt(start) == ' ') start++;
        while (end > start && value.charAt(end - 1) == ' ') end--;
        return value.substring(start, end);
    }

    // Match firmware and iPhone. Joiners and other non-bidi format characters
    // are valid in names, including multi-code-point emoji.
    private static boolean forbidden(int c) {
        return Character.isISOControl(c) || c == 0x061c || c == 0x200e || c == 0x200f ||
                (c >= 0x202a && c <= 0x202e) || (c >= 0x2066 && c <= 0x2069);
    }

    private static byte[] text(String value, int max, boolean required) {
        byte[] bytes = value.getBytes(StandardCharsets.UTF_8);
        if ((required && value.isEmpty()) || bytes.length > max || !value.equals(trimSpaces(value)) ||
                !value.equals(new String(bytes, StandardCharsets.UTF_8)) ||
                value.codePoints().anyMatch(AccessProtocol::forbidden))
            throw new IllegalArgumentException("Enter a device label (up to 48 UTF-8 bytes) and optional unit (up to 24).");
        return bytes;
    }

    private static String readText(ByteBuffer in, int max, boolean required) throws CharacterCodingException {
        String value = StandardCharsets.UTF_8.newDecoder().decode(ByteBuffer.wrap(read(in, unsigned(in)))).toString();
        text(value, max, required);
        return value;
    }

    private static int unsigned(ByteBuffer in) { return Byte.toUnsignedInt(in.get()); }
    private static int unsignedShort(ByteBuffer in) { return Short.toUnsignedInt(in.getShort()); }
    private static byte[] read(ByteBuffer in, int size) {
        byte[] bytes = new byte[size];
        in.get(bytes);
        return bytes;
    }

    private static void check(boolean valid) {
        if (!valid) throw new IllegalArgumentException("Invalid access message.");
    }

    private AccessProtocol() {}
}
