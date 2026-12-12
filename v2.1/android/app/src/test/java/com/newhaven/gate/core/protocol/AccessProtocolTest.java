package com.newhaven.gate.core.protocol;

import static com.newhaven.gate.core.domain.Access.*;
import static com.newhaven.gate.core.protocol.AccessProtocol.*;
import static com.newhaven.gate.core.protocol.EnrollmentCode.*;
import static org.junit.Assert.*;

import com.newhaven.gate.core.domain.AccessState;
import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;
import java.util.Arrays;
import java.util.UUID;
import org.junit.Test;

public class AccessProtocolTest extends WireFixture {
    @Test public void allRequestsAndRepliesMatchSharedWireVectors() {
        assertArrayEquals(phone, enrollment.id());
        assertEquals("ABF178DBF354", requestID(phone));
        assertEquals(fixture.optString("requestQR"), qr(gate, bytes("phoneDer")));
        var status = status(id, gate);
        assertArrayEquals(bytes("statusRequest"), encode(status));
        assertEquals(OWNER, ReplyDecoder.decode(status, bytes("statusResponse")).role());
        var list = list(id, gate, 0, 0);
        assertArrayEquals(bytes("listRequest"), encode(list));
        var roster = ReplyDecoder.decode(list, bytes("listResponse"));
        assertEquals(END, roster.next());
        assertEquals(1, roster.devices().size());
        var device = roster.devices().get(0);
        assertArrayEquals(phone, device.id());
        assertEquals("Alice", device.label());
        assertEquals("2B", device.unit());
        assertTrue(device.enabled());
        assertEquals(2, device.generation());
        assertEquals(0x100000001L, roster.token());
        var grant = grant(id, gate, 7, enrollment, " Alice ", "2B");
        assertArrayEquals(bytes("grantRequest"), encode(grant));
        assertEquals(8, ReplyDecoder.decode(grant, bytes("grantResponse")).revision());
        var revoke = delete(id, gate, 8, phone);
        assertArrayEquals(bytes("revokeRequest"), encode(revoke));
        assertEquals(9, ReplyDecoder.decode(revoke, bytes("revokeResponse")).revision());
        var ped = ped(id, gate, 0x200000001L);
        assertArrayEquals(bytes("pedRequest"), encode(ped));
        assertEquals(TENANT, ReplyDecoder.decode(ped, bytes("pedResponse")).role());
    }

    @Test public void malformedOrUnrelatedReceiptsFailClosed() {
        var request = ped(id, gate, 0x200000001L);
        byte[] valid = bytes("pedResponse");
        for (int i : new int[]{1,2,3,10,24,25,26}) {
            byte[] corrupt = valid.clone();
            corrupt[i] = (byte)255;
            assertThrows(IllegalArgumentException.class, () -> ReplyDecoder.decode(request, corrupt));
        }
        assertThrows(IllegalArgumentException.class, () -> ReplyDecoder.decode(request, Arrays.copyOf(valid, 24)));
        byte[] wrongDevice = bytes("grantResponse");
        wrongDevice[35] ^= 1;
        assertThrows(IllegalArgumentException.class, () ->
                ReplyDecoder.decode(grant(id, gate, 7, enrollment, "Alice", ""), wrongDevice));
    }

    @Test public void lifecycleVectorsAndDisabledStatus() {
        for (boolean enabled : new boolean[]{false, true}) {
            String key = enabled ? "enable" : "disable";
            byte[] vector = bytes(key + "Request");
            ByteBuffer frame = ByteBuffer.wrap(vector);
            Request change = setEnabled(new UUID(frame.getLong(4), frame.getLong(12)), gate,
                    Integer.toUnsignedLong(frame.getInt(20)), phone, enabled);
            assertArrayEquals(vector, encode(change));
            assertEquals(enabled, change.desiredEnabled());
            assertEquals(OK, ReplyDecoder.decode(change, bytes(key + "Response")).result());
        }
        byte[] frame = bytes("disabledResponse");
        ByteBuffer header = ByteBuffer.wrap(frame);
        var status = status(new UUID(header.getLong(4), header.getLong(12)), gate);
        var state = new AccessState();
        state.accept(status, ReplyDecoder.decode(status, frame));
        assertEquals(DISABLED, state.role());
        assertFalse(state.canPulse());
        assertFalse(state.owner());
        assertEquals(0, state.token());
        frame[34] = 1;
        assertThrows(IllegalArgumentException.class, () -> ReplyDecoder.decode(status, frame));
    }

    @Test public void oldFramesBadTokensAndMalformedRowsFailClosed() {
        byte[] old = bytes("statusResponse");
        old[2] = 2;
        assertThrows(IllegalArgumentException.class, () -> ReplyDecoder.decode(status(id, gate), old));
        for (long token : new long[]{0, 1, 0x100000000L}) {
            byte[] invalid = bytes("statusResponse");
            ByteBuffer.wrap(invalid).putLong(27, token);
            assertThrows(IllegalArgumentException.class, () -> ReplyDecoder.decode(status(id, gate), invalid));
            assertThrows(IllegalArgumentException.class, () -> ped(id, gate, token));
        }
        for (int offset : new int[]{35, 37, 70, 71}) {
            byte[] invalid = bytes("listResponse");
            invalid[offset] = offset == 35 ? 0 : (byte) 255;
            assertThrows(IllegalArgumentException.class, () -> ReplyDecoder.decode(list(id, gate, 0, 0), invalid));
        }
        byte[] disabled = bytes("listResponse");
        disabled[70] = 0;
        assertFalse(ReplyDecoder.decode(list(id, gate, 0, 0), disabled).devices().get(0).enabled());
    }

    @Test public void movementUsesFreshTokenAndRejectsReusedOrChangedGeneration() {
        Request request = ped(id, gate, 0x200000001L);
        var state = new AccessState();
        state.accept(request, ReplyDecoder.decode(request, bytes("pedResponse")));
        assertEquals(0x200000002L, state.token());
        for (long bad : new long[]{0x200000001L, 0x300000002L, 0x200000003L}) {
            byte[] invalid = bytes("pedResponse");
            ByteBuffer.wrap(invalid).putLong(27, bad);
            assertThrows(IllegalArgumentException.class, () -> ReplyDecoder.decode(request, invalid));
        }
        state.clear();
        assertEquals(0, state.token());
    }

    @Test public void disabledOrErrorCannotReturnActionableToken() {
        byte[] frame = bytes("disabledResponse");
        ByteBuffer.wrap(frame).putLong(27, 0x100000001L);
        assertThrows(IllegalArgumentException.class, () -> ReplyDecoder.decode(status(id, gate), frame));
        frame[24] = DENIED;
        frame[25] = OWNER;
        assertThrows(IllegalArgumentException.class, () -> ReplyDecoder.decode(status(id, gate), frame));
        ByteBuffer.wrap(frame).putLong(27, 0);
        assertEquals(DENIED, ReplyDecoder.decode(status(id, gate), frame).result());
    }

    private byte[] rosterWithText(String label, String unit) {
        byte[] name = label.getBytes(StandardCharsets.UTF_8);
        byte[] home = unit.getBytes(StandardCharsets.UTF_8);
        ByteBuffer reply = ByteBuffer.allocate(75 + 2 + name.length + home.length);
        reply.put(bytes("listResponse"), 0, 75).put((byte) name.length).put(name).put((byte) home.length).put(home);
        reply.putShort(0, (short) (reply.capacity() - 2));
        return reply.array();
    }

    @Test public void joinedEmojiAndOtherFormatCharactersSurviveBothDirections() {
        String label = "👩‍💻\u00a0";
        String unit = "\u200c2B";
        assertArrayEquals(encode(grant(id, gate, 7, enrollment, label, unit)),
                encode(grant(id, gate, 7, enrollment, "  " + label + " ", " " + unit + "  ")));
        Device saved = ReplyDecoder.decode(list(id, gate, 0, 0), rosterWithText(label, unit)).devices().get(0);
        assertEquals(label, saved.label());
        assertEquals(unit, saved.unit());
    }

    @Test public void rejectControlsBeforeTrimmingAndRejectUntrimmedWireFields() {
        Request list = list(id, gate, 0, 0);
        for (int cp : new int[]{0, 9, 10, 13, 31, 127, 128, 159, 0x061c, 0x200e, 0x200f,
                0x202a, 0x202b, 0x202c, 0x202d, 0x202e, 0x2066, 0x2067, 0x2068, 0x2069}) {
            String control = Character.toString((char) cp);
            assertThrows(IllegalArgumentException.class, () -> grant(id, gate, 7, enrollment, control + "Alice", ""));
            assertThrows(IllegalArgumentException.class, () -> grant(id, gate, 7, enrollment, "Alice", "2B" + control));
            assertThrows(IllegalArgumentException.class, () -> ReplyDecoder.decode(list, rosterWithText("Ali" + control + "ce", "")));
            assertThrows(IllegalArgumentException.class, () -> ReplyDecoder.decode(list, rosterWithText("Alice", control)));
        }
        assertThrows(IllegalArgumentException.class, () -> ReplyDecoder.decode(list, rosterWithText(" Alice", "")));
        assertThrows(IllegalArgumentException.class, () -> ReplyDecoder.decode(list, rosterWithText("Alice", "2B ")));
    }

    @Test public void nonBreakingSpaceRemainsPartOfLabel() {
        byte[] encoded = encode(grant(id, gate, 7, enrollment, " Alice\u00a0 ", ""));
        byte[] expected = "Alice\u00a0".getBytes(StandardCharsets.UTF_8);
        assertArrayEquals(expected, Arrays.copyOfRange(encoded, encoded.length - expected.length - 1, encoded.length - 1));
    }

    @Test public void legacyOwnerSwitchMatchesBothWireVectorsAndAllowsNoOp() {
        Request on = setLegacy(id, gate, 7, true);
        Request off = setLegacy(id, gate, 8, false);
        assertArrayEquals(bytes("legacyOnRequest"), encode(on));
        assertArrayEquals(bytes("legacyOffRequest"), encode(off));
        assertTrue(on.needsReceipt() && on.desiredEnabled());
        assertTrue(off.needsReceipt() && !off.desiredEnabled());
        Reply enabled = ReplyDecoder.decode(on, bytes("legacyOnResponse"));
        assertTrue(enabled.grace() && enabled.legacyAvailable());
        Reply disabled = ReplyDecoder.decode(off, bytes("legacyOffResponse"));
        assertTrue(!disabled.grace() && disabled.legacyAvailable());
        byte[] same = bytes("legacyOnResponse");
        ByteBuffer.wrap(same).putInt(20, 7);
        assertEquals(7, ReplyDecoder.decode(on, same).revision());
        assertThrows(IllegalArgumentException.class, () -> setLegacy(id, gate, 0, true));
    }

    @Test public void rejectUnknownFlagsAndNonOwnerCapability() {
        Request query = status(id, gate);
        byte[] frame = bytes("statusResponse");
        frame[26] = 4;
        assertThrows(IllegalArgumentException.class, () -> ReplyDecoder.decode(query, frame));
        frame[25] = TENANT;
        frame[26] = 1;
        assertTrue(ReplyDecoder.decode(query, frame).grace());
        assertFalse(ReplyDecoder.decode(query, frame).legacyAvailable());
        frame[26] = 3;
        assertThrows(IllegalArgumentException.class, () -> ReplyDecoder.decode(query, frame));
        byte[] disabled = bytes("disabledResponse");
        disabled[26] = 2;
        assertThrows(IllegalArgumentException.class, () -> ReplyDecoder.decode(query, disabled));
        byte[] denied = bytes("legacyOnResponse");
        denied[24] = DENIED;
        denied[25] = TENANT;
        ByteBuffer.wrap(denied).putLong(27, 0);
        assertThrows(IllegalArgumentException.class, () -> ReplyDecoder.decode(setLegacy(id, gate, 7, true), denied));
    }
}
