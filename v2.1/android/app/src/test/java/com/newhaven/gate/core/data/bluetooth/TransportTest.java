package com.newhaven.gate.core.data.bluetooth;

import static org.junit.Assert.*;

import com.newhaven.gate.core.domain.GateAccess;
import com.newhaven.gate.core.domain.Access;
import com.newhaven.gate.core.protocol.ReplyDecoder;
import com.newhaven.gate.core.protocol.WireFixture;
import java.util.ArrayList;
import java.util.List;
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
        var move = Access.ped(id, gate, 0x200000001L);
        assertFalse(GateAccess.Outcome.finish(move, null, "lost", false).uncertain());
        assertTrue(GateAccess.Outcome.finish(move, null, "lost", true).uncertain());
        assertFalse(GateAccess.Outcome.finish(move, ReplyDecoder.decode(move, bytes("pedResponse")), null, true).uncertain());
        assertFalse(GateAccess.Outcome.finish(Access.status(id, gate), null, "lost", true).uncertain());
    }
}
