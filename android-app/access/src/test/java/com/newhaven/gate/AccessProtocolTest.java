package com.newhaven.gate;

import static com.newhaven.gate.AccessProtocol.*;
import static org.junit.Assert.*;

import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;
import java.util.Arrays;
import java.util.UUID;
import org.json.JSONObject;
import org.junit.Before;
import org.junit.Test;

public class AccessProtocolTest {
    private JSONObject fixture;
    private byte[] gate, phone;
    private UUID id;
    private Enrollment enrollment;

    private byte[] bytes(String field) {
        return java.util.HexFormat.of().parseHex(fixture.optString(field));
    }

    @Before public void vectors() throws Exception {
        try (var input = getClass().getResourceAsStream("/wire.json")) {
            fixture = new JSONObject(new String(input.readAllBytes(), StandardCharsets.UTF_8));
        }
        gate = bytes("gateId");
        phone = bytes("phoneId");
        ByteBuffer request = ByteBuffer.wrap(bytes("requestId"));
        id = new UUID(request.getLong(), request.getLong());
        enrollment = parseQR(fixture.optString("requestQR"), gate);
    }

    @Test public void allRequestsAndRepliesMatchSharedWireVectors() {
        assertArrayEquals(phone, enrollment.id());
        assertEquals("ABF178DBF354", requestID(phone));
        assertEquals(fixture.optString("requestQR"), qr(gate, bytes("phoneDer")));
        var status = status(id, gate);
        assertArrayEquals(bytes("statusRequest"), status.bytes());
        assertEquals(OWNER, status.decode(bytes("statusResponse")).role());
        var list = list(id, gate, 0, 0);
        assertArrayEquals(bytes("listRequest"), list.bytes());
        var roster = list.decode(bytes("listResponse"));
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
        assertArrayEquals(bytes("grantRequest"), grant.bytes());
        assertEquals(8, grant.decode(bytes("grantResponse")).revision());
        var revoke = delete(id, gate, 8, phone);
        assertArrayEquals(bytes("revokeRequest"), revoke.bytes());
        assertEquals(9, revoke.decode(bytes("revokeResponse")).revision());
        var ped = ped(id, gate, 0x200000001L);
        assertArrayEquals(bytes("pedRequest"), ped.bytes());
        assertEquals(TENANT, ped.decode(bytes("pedResponse")).role());
    }

    @Test public void malformedOrUnrelatedReceiptsFailClosed() {
        var request = ped(id, gate, 0x200000001L);
        byte[] valid = bytes("pedResponse");
        for (int i : new int[]{1,2,3,10,24,25,26}) {
            byte[] corrupt = valid.clone();
            corrupt[i] = (byte)255;
            assertThrows(IllegalArgumentException.class, () -> request.decode(corrupt));
        }
        assertThrows(IllegalArgumentException.class, () -> request.decode(Arrays.copyOf(valid, 24)));
        byte[] wrongDevice = bytes("grantResponse");
        wrongDevice[35] ^= 1;
        assertThrows(IllegalArgumentException.class, () ->
                grant(id, gate, 7, enrollment, "Alice", "").decode(wrongDevice));
    }

    @Test public void invalidRequestsCannotReachApproval() {
        String value = fixture.optString("requestQR");
        assertThrows(IllegalArgumentException.class, () -> parseQR(value, new byte[32]));
        assertThrows(IllegalArgumentException.class, () -> parseQR(value + "=", gate));
        byte[] invalid = enrollment.certificate().clone();
        invalid[invalid.length - 1] ^= 1;
        assertThrows(IllegalArgumentException.class, () -> parseQR(qr(gate, invalid), gate));
        for (String label : new String[]{"", " \t", "x\ny", "🚪".repeat(13), "a\u202eb"})
            assertThrows(IllegalArgumentException.class, () -> grant(id, gate, 7, enrollment, label, ""));
        grant(id, gate, 7, enrollment, "🚪".repeat(12), "é".repeat(12));
    }

    @Test public void savedRequestCanBeDecodedAtMessagingSize() throws Exception {
        String text = fixture.optString("requestQR");
        var matrix = RequestImage.encode(text);
        int width = 512;
        int[] pixels = new int[width * width];
        for (int y = 0; y < width; y++)
            for (int x = 0; x < width; x++)
                pixels[y * width + x] = matrix.get(x * 2, y * 2) ? 0xff000000 : 0xffffffff;
        assertEquals(text, RequestImage.decode(width, width, pixels));
    }

    @Test public void staleOrDeniedRoleCannotKeepManagementVisible() {
        AccessState state = new AccessState();
        var request = list(id, gate, 0, 0);
        state.accept(request, request.decode(bytes("listResponse")));
        assertTrue(state.complete());
        assertNotNull(state.find(hex(phone)));
        state.accept(status(id, gate), new Reply(8, DENIED, NONE, 0, 0, END, java.util.List.of()));
        assertFalse(state.owner());
        assertFalse(state.canPulse());
        assertNull(state.find(hex(phone)));
        state.accept(ped(id, gate, 0x200000001L), ped(id, gate, 0x200000001L).decode(bytes("pedResponse")));
        assertFalse(state.owner());
        assertTrue(state.canPulse());
        state.clear();
        assertFalse(state.canPulse());
    }

    @Test public void listRequiresCompleteConsistentRevision() {
        AccessState state = new AccessState();
        var first = new Reply(7, OK, OWNER, 0, 0x100000001L, 1, java.util.List.of(new Device(phone, true, 2, "Alice", "2B")));
        state.accept(list(id, gate, 0, 0), first);
        assertFalse(state.complete());
        assertNull(state.find(hex(phone)));
        assertThrows(IllegalArgumentException.class, () -> state.accept(list(id, gate, 7, 1),
                new Reply(8, OK, OWNER, 0, 0x100000001L, END, java.util.List.of())));
        assertFalse(state.owner());
    }

    @Test public void lifecycleVectorsAndDisabledStatus() {
        for (boolean enabled : new boolean[]{false, true}) {
            String key = enabled ? "enable" : "disable";
            byte[] vector = bytes(key + "Request");
            ByteBuffer frame = ByteBuffer.wrap(vector);
            Request change = setEnabled(new UUID(frame.getLong(4), frame.getLong(12)), gate,
                    Integer.toUnsignedLong(frame.getInt(20)), phone, enabled);
            assertArrayEquals(vector, change.bytes());
            assertEquals(enabled, change.desiredEnabled());
            assertEquals(OK, change.decode(bytes(key + "Response")).result());
        }
        byte[] frame = bytes("disabledResponse");
        ByteBuffer header = ByteBuffer.wrap(frame);
        var status = status(new UUID(header.getLong(4), header.getLong(12)), gate);
        var state = new AccessState();
        state.accept(status, status.decode(frame));
        assertEquals(DISABLED, state.role);
        assertFalse(state.canPulse());
        assertFalse(state.owner());
        assertEquals(0, state.token);
        frame[34] = 1;
        assertThrows(IllegalArgumentException.class, () -> status.decode(frame));
    }

    @Test public void oldFramesBadTokensAndMalformedRowsFailClosed() {
        byte[] old = bytes("statusResponse");
        old[2] = 2;
        assertThrows(IllegalArgumentException.class, () -> status(id, gate).decode(old));
        for (long token : new long[]{0, 1, 0x100000000L}) {
            byte[] invalid = bytes("statusResponse");
            ByteBuffer.wrap(invalid).putLong(27, token);
            assertThrows(IllegalArgumentException.class, () -> status(id, gate).decode(invalid));
            assertThrows(IllegalArgumentException.class, () -> ped(id, gate, token));
        }
        for (int offset : new int[]{35, 37, 70, 71}) {
            byte[] invalid = bytes("listResponse");
            invalid[offset] = offset == 35 ? 0 : (byte) 255;
            assertThrows(IllegalArgumentException.class, () -> list(id, gate, 0, 0).decode(invalid));
        }
        byte[] disabled = bytes("listResponse");
        disabled[70] = 0;
        assertFalse(list(id, gate, 0, 0).decode(disabled).devices().get(0).enabled());
    }

    private Reply page(int first, int count, int next) {
        var devices = new java.util.ArrayList<Device>();
        for (int i = first; i < first + count; i++) {
            byte[] key = phone.clone();
            key[0] = (byte) i;
            devices.add(new Device(key, i % 2 == 0, i + 1, "Same name", ""));
        }
        return new Reply(20, OK, OWNER, 0, 0x100000001L, next, devices);
    }

    @Test public void sixteenIncludingDisabledAndNoDuplicateOrOverflow() {
        var state = new AccessState();
        for (int i = 0; i < 16; i += 4) {
            state.accept(list(id, gate, i == 0 ? 0 : 20, i), page(i, 4, i == 12 ? END : i + 4));
        }
        assertTrue(state.complete());
        assertEquals(16, state.count());
        assertThrows(IllegalArgumentException.class, () -> state.accept(list(id, gate, 20, 15), page(16, 1, END)));
        assertFalse(state.complete());
        state.accept(list(id, gate, 0, 0), page(0, 4, 4));
        assertThrows(IllegalArgumentException.class, () -> state.accept(list(id, gate, 20, 4), page(3, 4, END)));
        assertFalse(state.complete());
    }

    @Test public void readbackNeedsMatchingKeyGenerationStateAndRevision() {
        var state = new AccessState();
        var list = list(id, gate, 0, 0);
        var disabled = new Device(phone, false, 8, "Alice", "");
        state.accept(list, new Reply(8, OK, OWNER, 0, 0x100000001L, END, java.util.List.of(disabled)));
        assertTrue(state.matchesChange(SET_ENABLED, hex(phone), 7, false));
        assertFalse(state.matchesChange(SET_ENABLED, hex(phone), 7, true));
        assertFalse(state.matchesChange(SET_ENABLED, hex(gate), 7, false));
        assertFalse(state.matchesChange(DELETE, hex(phone), 7, false));
        assertFalse(state.matchesChange(GRANT, hex(phone), 7, true));
        state.accept(list, new Reply(9, OK, OWNER, 0, 0x100000001L, END, java.util.List.of(disabled)));
        assertFalse(state.matchesChange(SET_ENABLED, hex(phone), 8, false));
        state.accept(list, new Reply(9, OK, OWNER, 0, 0x100000001L, END, java.util.List.of()));
        assertTrue(state.matchesChange(DELETE, hex(phone), 8, false));
        assertFalse(state.matchesChange(DELETE, hex(phone), 7, false));
        assertFalse(state.matchesChange(DELETE, hex(phone), 0, false));
        var added = new Device(phone, true, 10, "Alice", "");
        state.accept(list, new Reply(10, OK, OWNER, 0, 0x100000001L, END, java.util.List.of(added)));
        assertTrue(state.matchesChange(GRANT, hex(phone), 9, true));
        assertFalse(state.matchesChange(DELETE, hex(phone), 8, false));
    }

    @Test public void sameRequestOpensExistingRecordUntilDeletedThenUsesNormalGrant() {
        var state = new AccessState();
        var list = list(id, gate, 0, 0);
        assertThrows(IllegalStateException.class, () -> state.review(enrollment));
        state.accept(list, list.decode(bytes("listResponse")));
        assertEquals(AccessState.Review.EXISTING, state.review(enrollment));
        state.accept(list, list.decode(bytes("disabledListResponse")));
        assertEquals(AccessState.Review.EXISTING, state.review(enrollment));
        assertFalse(state.find(hex(phone)).enabled());
        state.accept(list, new Reply(10, OK, OWNER, 0, 0x100000001L, END, java.util.List.of()));
        assertEquals(AccessState.Review.ADD, state.review(enrollment));
        var again = grant(UUID.randomUUID(), gate, state.revision, enrollment, "Alice", "2B");
        assertEquals(10, again.revision());
        assertArrayEquals(phone, again.target());
    }

    @Test public void fullRosterBlocksOnlyUnknownKeys() {
        var state = new AccessState();
        for (int i = 0; i < 16; i += 4)
            state.accept(list(id, gate, i == 0 ? 0 : 20, i), page(i, 4, i == 12 ? END : i + 4));
        assertEquals(AccessState.Review.FULL, state.review(enrollment));
        var first = state.roster().iterator().next();
        assertEquals(AccessState.Review.EXISTING, state.review(new Enrollment(new byte[0], first.id())));
    }

    @Test public void movementUsesFreshTokenAndRejectsReusedOrChangedGeneration() {
        Request request = ped(id, gate, 0x200000001L);
        var state = new AccessState();
        state.accept(request, request.decode(bytes("pedResponse")));
        assertEquals(0x200000002L, state.token);
        for (long bad : new long[]{0x200000001L, 0x300000002L, 0x200000003L}) {
            byte[] invalid = bytes("pedResponse");
            ByteBuffer.wrap(invalid).putLong(27, bad);
            assertThrows(IllegalArgumentException.class, () -> request.decode(invalid));
        }
        state.clear();
        assertEquals(0, state.token);
    }

    @Test public void disabledOrErrorCannotReturnActionableToken() {
        byte[] frame = bytes("disabledResponse");
        ByteBuffer.wrap(frame).putLong(27, 0x100000001L);
        assertThrows(IllegalArgumentException.class, () -> status(id, gate).decode(frame));
        frame[24] = DENIED;
        frame[25] = OWNER;
        assertThrows(IllegalArgumentException.class, () -> status(id, gate).decode(frame));
        ByteBuffer.wrap(frame).putLong(27, 0);
        assertEquals(DENIED, status(id, gate).decode(frame).result());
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
        assertArrayEquals(grant(id, gate, 7, enrollment, label, unit).bytes(),
                grant(id, gate, 7, enrollment, "  " + label + " ", " " + unit + "  ").bytes());
        Device saved = list(id, gate, 0, 0).decode(rosterWithText(label, unit)).devices().get(0);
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
            assertThrows(IllegalArgumentException.class, () -> list.decode(rosterWithText("Ali" + control + "ce", "")));
            assertThrows(IllegalArgumentException.class, () -> list.decode(rosterWithText("Alice", control)));
        }
        assertThrows(IllegalArgumentException.class, () -> list.decode(rosterWithText(" Alice", "")));
        assertThrows(IllegalArgumentException.class, () -> list.decode(rosterWithText("Alice", "2B ")));
    }

    @Test public void nonBreakingSpaceRemainsPartOfLabel() {
        byte[] encoded = grant(id, gate, 7, enrollment, " Alice\u00a0 ", "").bytes();
        byte[] expected = "Alice\u00a0".getBytes(StandardCharsets.UTF_8);
        assertArrayEquals(expected, Arrays.copyOfRange(encoded, encoded.length - expected.length - 1, encoded.length - 1));
    }

    @Test public void legacyOwnerSwitchMatchesBothWireVectorsAndAllowsNoOp() {
        Request on = setLegacy(id, gate, 7, true);
        Request off = setLegacy(id, gate, 8, false);
        assertArrayEquals(bytes("legacyOnRequest"), on.bytes());
        assertArrayEquals(bytes("legacyOffRequest"), off.bytes());
        assertTrue(on.needsReceipt() && on.desiredEnabled());
        assertTrue(off.needsReceipt() && !off.desiredEnabled());
        Reply enabled = on.decode(bytes("legacyOnResponse"));
        assertTrue(enabled.grace() && enabled.legacyAvailable());
        Reply disabled = off.decode(bytes("legacyOffResponse"));
        assertTrue(!disabled.grace() && disabled.legacyAvailable());
        byte[] same = bytes("legacyOnResponse");
        ByteBuffer.wrap(same).putInt(20, 7);
        assertEquals(7, on.decode(same).revision());
        assertThrows(IllegalArgumentException.class, () -> setLegacy(id, gate, 0, true));
    }

    @Test public void rejectUnknownFlagsAndNonOwnerCapability() {
        Request query = status(id, gate);
        byte[] frame = bytes("statusResponse");
        frame[26] = 4;
        assertThrows(IllegalArgumentException.class, () -> query.decode(frame));
        frame[25] = TENANT;
        frame[26] = 1;
        assertTrue(query.decode(frame).grace());
        assertFalse(query.decode(frame).legacyAvailable());
        frame[26] = 3;
        assertThrows(IllegalArgumentException.class, () -> query.decode(frame));
        byte[] disabled = bytes("disabledResponse");
        disabled[26] = 2;
        assertThrows(IllegalArgumentException.class, () -> query.decode(disabled));
        byte[] denied = bytes("legacyOnResponse");
        denied[24] = DENIED;
        denied[25] = TENANT;
        ByteBuffer.wrap(denied).putLong(27, 0);
        assertThrows(IllegalArgumentException.class, () -> setLegacy(id, gate, 7, true).decode(denied));
    }

    @Test public void onlyCompleteCapableOwnerRosterConfirmsLegacyChange() {
        AccessState state = new AccessState();
        Request query = list(id, gate, 0, 0);
        state.accept(query, query.decode(bytes("listResponse")));
        assertFalse(state.canShowLegacy());
        assertFalse(state.matchesChange(SET_LEGACY, "", 6, false));
        byte[] frame = bytes("listResponse");
        frame[26] = 3;
        state.accept(query, query.decode(frame));
        assertTrue(state.canShowLegacy());
        assertTrue(state.matchesChange(SET_LEGACY, "", 6, true));
        assertTrue(state.matchesChange(SET_LEGACY, "", 7, true));
        assertFalse(state.matchesChange(SET_LEGACY, "", 6, false));
        assertFalse(state.matchesChange(SET_LEGACY, "", 5, true));
        assertFalse(state.matchesChange(SET_LEGACY, hex(phone), 6, true));
        state.clear();
        assertFalse(state.canShowLegacy());
        assertFalse(state.grace);
        state.accept(query, new Reply(7, OK, OWNER, 2, 0x100000001L, 1, java.util.List.of()));
        assertFalse(state.canShowLegacy());
        assertThrows(IllegalArgumentException.class, () -> state.accept(list(id, gate, 7, 1),
                new Reply(7, OK, OWNER, 0, 0x100000001L, END, java.util.List.of())));
        assertFalse(state.owner());
    }

    @Test public void unresolvedReceiptBlocksEveryWriteUntilReconciled() {
        for (int pending : new int[]{PED, GRANT, DELETE, SET_ENABLED, SET_LEGACY}) {
            assertTrue(AccessState.mayStart(pending, STATUS));
            assertTrue(AccessState.mayStart(pending, LIST));
            for (int next : new int[]{PED, GRANT, DELETE, SET_ENABLED, SET_LEGACY})
                assertFalse(AccessState.mayStart(pending, next));
        }
        assertTrue(AccessState.mayStart(0, PED));
    }

    @Test public void ambiguousMovementAndWritesNeedDifferentRecovery() {
        assertTrue(AccessState.uncertain(PED).contains("Check the gate"));
        assertTrue(AccessState.uncertain(DELETE).contains("Refresh devices"));
        assertFalse(status(id, gate).needsReceipt());
        assertTrue(ped(id, gate, 0x200000001L).needsReceipt());
    }
}
