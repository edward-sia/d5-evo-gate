package com.newhaven.gate;

import java.nio.ByteBuffer;
import javax.net.ssl.*;

final class ReplyBuffer {
    private final ByteBuffer reply = ByteBuffer.allocate(AccessProtocol.MAX_BODY + 2);

    AccessProtocol.Reply append(ByteBuffer plain, AccessProtocol.Request request) throws SSLException {
        plain.flip();
        if (plain.remaining() > reply.remaining()) throw new SSLException("Oversized gate reply.");
        reply.put(plain);
        plain.clear();
        if (reply.position() >= 2) {
            int size = Short.toUnsignedInt(reply.getShort(0)) + 2;
            if (size < 27 || size > reply.capacity() || reply.position() > size)
                throw new SSLException("Invalid gate reply length.");
            if (reply.position() == size)
                return request.decode(java.util.Arrays.copyOf(reply.array(), size));
        }
        return null;
    }
}
