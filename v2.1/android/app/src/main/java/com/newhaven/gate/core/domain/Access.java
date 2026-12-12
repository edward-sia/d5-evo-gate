package com.newhaven.gate.core.domain;

import java.nio.charset.StandardCharsets;
import java.util.List;
import java.util.UUID;

public final class Access {
    public static final int MAX_TENANTS = 16;
    public static final int STATUS = 1, LIST = 2, GRANT = 3, DELETE = 4, PED = 5, SET_ENABLED = 6, SET_LEGACY = 7;
    public static final int NONE = 0, TENANT = 1, OWNER = 2, DISABLED = 3;
    public static final int OK = 0, DENIED = 1, STALE = 2, INVALID = 3, FULL = 4,
            REVOKED = 5, BUSY = 6, STORAGE = 7, CONFLICT = 8;
    public static final int END = 65535;

    public record Device(byte[] id, boolean enabled, long generation, String label, String unit) {}
    public record Enrollment(byte[] certificate, byte[] id) {}
    public record Grant(byte[] certificate, String label, String unit) {}

    public record Reply(long revision, int result, int role, boolean grace, boolean legacyAvailable,
                        long token, int next, List<Device> devices) {}

    public record Request(int operation, UUID id, byte[] gateId, long revision, int cursor, long token,
                          byte[] target, boolean desiredEnabled, Grant grant) {
        public boolean changesAccess() { return Access.changesAccess(operation); }
        public boolean needsReceipt() { return changesAccess() || operation == PED; }
    }

    public static boolean changesAccess(int operation) {
        return operation == GRANT || operation == DELETE || operation == SET_ENABLED || operation == SET_LEGACY;
    }

    public static String requestID(byte[] id) { return hex(id).substring(0, 12); }

    public static String hex(byte[] bytes) {
        String digits = "0123456789ABCDEF";
        StringBuilder result = new StringBuilder(bytes.length * 2);
        for (byte b : bytes) result.append(digits.charAt((b & 255) >> 4)).append(digits.charAt(b & 15));
        return result.toString();
    }

    public static final int MAX_CERT = 768;

    public static boolean validToken(long token) {
        return (token >>> 32) != 0 && (int) token != 0;
    }

    public static Request status(UUID id, byte[] gate) {
        return request(STATUS, id, gate, 0, 0, 0, null, false, null);
    }

    public static Request ped(UUID id, byte[] gate, long token) {
        check(validToken(token));
        return request(PED, id, gate, 0, 0, token, null, false, null);
    }

    public static Request list(UUID id, byte[] gate, long revision, int cursor) {
        check(cursor >= 0 && cursor < MAX_TENANTS && ((cursor == 0) == (revision == 0)));
        return request(LIST, id, gate, revision, cursor, 0, null, false, null);
    }

    public static Request grant(UUID id, byte[] gate, long revision, Enrollment phone, String label, String unit) {
        check(revision > 0);
        byte[] cert = phone.certificate();
        check(cert.length > 0 && cert.length <= MAX_CERT && phone.id().length == 32);
        String name = trimSpaces(label);
        validateField(name, 48, true);
        String home = trimSpaces(unit);
        validateField(home, 24, false);
        return request(GRANT, id, gate, revision, 0, 0, phone.id(), true, new Grant(cert.clone(), name, home));
    }

    public static Request delete(UUID id, byte[] gate, long revision, byte[] target) {
        check(revision > 0 && target.length == 32);
        return request(DELETE, id, gate, revision, 0, 0, target, false, null);
    }

    public static Request setEnabled(UUID id, byte[] gate, long revision, byte[] target, boolean enabled) {
        check(revision > 0 && target.length == 32);
        return request(SET_ENABLED, id, gate, revision, 0, 0, target, enabled, null);
    }

    public static Request setLegacy(UUID id, byte[] gate, long revision, boolean enabled) {
        check(revision > 0);
        return request(SET_LEGACY, id, gate, revision, 0, 0, null, enabled, null);
    }

    private static Request request(int op, UUID id, byte[] gate, long revision, int cursor, long token,
                                   byte[] target, boolean enabled, Grant grant) {
        check(gate.length == 32 && revision >= 0 && revision <= 0xffffffffL);
        return new Request(op, id, gate.clone(), revision, cursor, token,
                target == null ? null : target.clone(), enabled, grant);
    }

    private static String trimSpaces(String value) {
        int start = 0, end = value.length();
        while (start < end && value.charAt(start) == ' ') start++;
        while (end > start && value.charAt(end - 1) == ' ') end--;
        return value.substring(start, end);
    }

    private static boolean forbidden(int c) {
        return Character.isISOControl(c) || c == 0x061c || c == 0x200e || c == 0x200f ||
                (c >= 0x202a && c <= 0x202e) || (c >= 0x2066 && c <= 0x2069);
    }

    public static void validateField(String value, int max, boolean required) {
        byte[] bytes = value.getBytes(StandardCharsets.UTF_8);
        if ((required && value.isEmpty()) || bytes.length > max || !value.equals(trimSpaces(value)) ||
                !value.equals(new String(bytes, StandardCharsets.UTF_8)) ||
                value.codePoints().anyMatch(Access::forbidden))
            throw new IllegalArgumentException("Enter a device label (up to 48 UTF-8 bytes) and optional unit (up to 24).");
    }

    private static void check(boolean valid) {
        if (!valid) throw new IllegalArgumentException("Invalid access message.");
    }

    private Access() {}
}
