package com.newhaven.gate.core.data.bluetooth;

import java.util.ArrayDeque;
import java.util.Arrays;

final class GattFrames {
    private final ArrayDeque<byte[]> writes = new ArrayDeque<>();
    private int limit = 244, sending = 1, receiving = 1;

    boolean negotiate(int available) {
        limit = Math.min(limit, available);
        return limit >= 20;
    }

    void subscribe() { writes.add(new byte[]{0, 0, (byte) limit}); }
    boolean isEmpty() { return writes.isEmpty(); }
    byte[] remove() { return writes.remove(); }
    void clear() { writes.clear(); }

    void enqueue(byte[] bytes) {
        for (int offset = 0; offset < bytes.length; offset += limit - 2) {
            require(sending < 65535 && writes.size() < 512, "Output limit exceeded.");
            int size = Math.min(limit - 2, bytes.length - offset);
            byte[] frame = new byte[size + 2];
            frame[0] = (byte) (sending >> 8);
            frame[1] = (byte) sending++;
            System.arraycopy(bytes, offset, frame, 2, size);
            writes.add(frame);
        }
    }

    byte[] payload(boolean expected, byte[] bytes) {
        require(expected && bytes != null && bytes.length >= 3 && bytes.length <= limit, "Invalid indication.");
        int sequence = (Byte.toUnsignedInt(bytes[0]) << 8) | Byte.toUnsignedInt(bytes[1]);
        require(sequence == receiving++, "Out-of-order indication.");
        return Arrays.copyOfRange(bytes, 2, bytes.length);
    }

    private static void require(boolean ok, String message) {
        if (!ok) throw new IllegalStateException(message);
    }
}
