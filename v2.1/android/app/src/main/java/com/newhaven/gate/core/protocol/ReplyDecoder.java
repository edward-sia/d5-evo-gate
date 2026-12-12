package com.newhaven.gate.core.protocol;

import static com.newhaven.gate.core.domain.Access.*;
import static com.newhaven.gate.core.protocol.AccessProtocol.*;

import java.nio.BufferUnderflowException;
import java.nio.ByteBuffer;
import java.nio.charset.CharacterCodingException;
import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Collections;
import java.util.List;
import java.util.UUID;

public final class ReplyDecoder {
    public static Reply decode(Request request, byte[] frame) {
        int operation = request.operation();
        long revision = request.revision();
        int cursor = request.cursor();
        try {
            ByteBuffer in = ByteBuffer.wrap(frame);
            check(frame.length <= MAX_BODY + 2 && unsignedShort(in) == frame.length - 2);
            if (unsigned(in) != VERSION) throw new IllegalArgumentException("Update required");
            check(unsigned(in) == operation);
            check(new UUID(in.getLong(), in.getLong()).equals(request.id()));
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
                if (request.changesAccess() || operation == LIST) check(role == OWNER);
                if (operation == PED) {
                    long previous = request.token();
                    check(token == previous + 1 && (token >>> 32) == (previous >>> 32));
                }
                if (request.changesAccess()) {
                    boolean canBeUnchanged = operation == SET_ENABLED || operation == SET_LEGACY;
                    check(current == revision + 1 || (canBeUnchanged && current == revision));
                }
                if (operation == GRANT) check(MessageDigest.isEqual(request.target(), read(in, 32)));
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
            return new Reply(current, result, role, (flags & 1) != 0, role == OWNER && (flags & 2) != 0,
                    token, next, Collections.unmodifiableList(devices));
        } catch (BufferUnderflowException | CharacterCodingException error) {
            throw new IllegalArgumentException("Invalid gate reply.", error);
        }
    }

    private static String readText(ByteBuffer in, int max, boolean required) throws CharacterCodingException {
        String value = StandardCharsets.UTF_8.newDecoder().decode(ByteBuffer.wrap(read(in, unsigned(in)))).toString();
        validateField(value, max, required);
        return value;
    }

    private static int unsigned(ByteBuffer in) { return Byte.toUnsignedInt(in.get()); }
    private static int unsignedShort(ByteBuffer in) { return Short.toUnsignedInt(in.getShort()); }
    private static byte[] read(ByteBuffer in, int size) {
        byte[] bytes = new byte[size];
        in.get(bytes);
        return bytes;
    }

    private ReplyDecoder() {}
}
