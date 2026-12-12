package com.newhaven.gate;

import static org.junit.Assert.*;

import java.nio.ByteBuffer;
import java.util.ArrayList;
import java.util.List;
import javax.net.ssl.SSLException;
import org.junit.Test;

public class TransportTest extends WireFixture {
    @Test public void firstFreshAdvertisementGoesOnlyToNewestRequest() {
        var scan = new ScanRequest<String>();
        var seen = new ArrayList<String>();
        scan.await(10, value -> fail(), reason -> fail());
        scan.await(20, seen::add, reason -> fail());
        assertNull(scan.take(19));
        scan.take(20).accept("gate");
        assertNull(scan.take(21));
        assertEquals(List.of("gate"), seen);
        scan.await(30, value -> fail(), reason -> fail());
        scan.clear();
        assertNull(scan.take(31));
    }

    @Test public void negotiatedMtuAndBoundedSequencedFrames() {
        var frames = new GattFrames();
        assertTrue(frames.negotiate(20));
        frames.subscribe();
        frames.enqueue(new byte[19]);
        assertArrayEquals(new byte[]{0, 0, 20}, frames.remove());
        var first = frames.remove();
        assertEquals(20, first.length);
        assertEquals(1, first[1]);
        assertArrayEquals(new byte[]{0, 2, 0}, frames.remove());
        assertArrayEquals(new byte[]{7}, frames.payload(true, new byte[]{0, 1, 7}));
        assertThrows(IllegalStateException.class, () -> frames.payload(true, new byte[]{0, 1, 7}));
        frames.enqueue(new byte[18 * 512]);
        assertThrows(IllegalStateException.class, () -> frames.enqueue(new byte[1]));
        frames.clear();
        assertTrue(frames.isEmpty());
        assertFalse(new GattFrames().negotiate(19));
    }

    @Test public void tlsConsumptionWithoutReceiptIsUncertainEvenBeforeGattWrite() {
        var move = AccessProtocol.ped(id, gate, 0x200000001L);
        assertFalse(AccessClient.Outcome.finish(move, null, "lost", false).uncertain());
        assertTrue(AccessClient.Outcome.finish(move, null, "lost", true).uncertain());
        assertFalse(AccessClient.Outcome.finish(move, move.decode(bytes("pedResponse")), null, true).uncertain());
        assertFalse(AccessClient.Outcome.finish(AccessProtocol.status(id, gate), null, "lost", true).uncertain());
    }

    @Test public void fragmentedReceiptNeedsExactLength() throws Exception {
        var request = AccessProtocol.status(id, gate);
        var frame = bytes("statusResponse");
        var plain = ByteBuffer.allocate(frame.length + 1);
        var reply = new ReplyBuffer();
        assertNull(reply.append(plain.put(frame[0]), request));
        assertEquals(AccessProtocol.OWNER, reply.append(plain.put(frame, 1, frame.length - 1), request).role());
        assertThrows(SSLException.class, () -> new ReplyBuffer().append(plain.put(frame).put((byte) 1), request));
    }
}
