package com.newhaven.gate.core.data.transport;

import static org.junit.Assert.*;

import com.newhaven.gate.core.domain.Access;
import com.newhaven.gate.core.domain.Access;
import com.newhaven.gate.core.protocol.WireFixture;
import java.nio.ByteBuffer;
import javax.net.ssl.SSLException;
import org.junit.Test;

public class ReplyBufferTest extends WireFixture {
    @Test public void fragmentedReceiptNeedsExactLength() throws Exception {
        var request = Access.status(id, gate);
        var frame = bytes("statusResponse");
        var plain = ByteBuffer.allocate(frame.length + 1);
        var reply = new ReplyBuffer();
        assertNull(reply.append(plain.put(frame[0]), request));
        assertEquals(Access.OWNER, reply.append(plain.put(frame, 1, frame.length - 1), request).role());
        assertThrows(SSLException.class, () -> new ReplyBuffer().append(plain.put(frame).put((byte) 1), request));
    }
}
