package com.newhaven.gate.core.domain;

import static com.newhaven.gate.core.domain.Access.*;
import static org.junit.Assert.*;

import com.newhaven.gate.core.protocol.ReplyDecoder;
import com.newhaven.gate.core.protocol.WireFixture;
import java.util.UUID;
import org.junit.Test;

public class AccessStateTest extends WireFixture {
    @Test public void staleOrDeniedRoleCannotKeepManagementVisible() {
        AccessState state = new AccessState();
        var request = list(id, gate, 0, 0);
        state.accept(request, ReplyDecoder.decode(request, bytes("listResponse")));
        assertTrue(state.complete());
        assertNotNull(state.find(hex(phone)));
        state.accept(status(id, gate), new Reply(8, DENIED, NONE, false, false, 0, END, java.util.List.of()));
        assertFalse(state.owner());
        assertFalse(state.canPulse());
        assertNull(state.find(hex(phone)));
        state.accept(ped(id, gate, 0x200000001L), ReplyDecoder.decode(ped(id, gate, 0x200000001L), bytes("pedResponse")));
        assertFalse(state.owner());
        assertTrue(state.canPulse());
        state.clear();
        assertFalse(state.canPulse());
    }

    @Test public void listRequiresCompleteConsistentRevision() {
        AccessState state = new AccessState();
        var first = new Reply(7, OK, OWNER, false, false, 0x100000001L, 1, java.util.List.of(new Device(phone, true, 2, "Alice", "2B")));
        state.accept(list(id, gate, 0, 0), first);
        assertFalse(state.complete());
        assertNull(state.find(hex(phone)));
        assertThrows(IllegalArgumentException.class, () -> state.accept(list(id, gate, 7, 1),
                new Reply(8, OK, OWNER, false, false, 0x100000001L, END, java.util.List.of())));
        assertFalse(state.owner());
    }

    private Reply page(int first, int count, int next) {
        var devices = new java.util.ArrayList<Device>();
        for (int i = first; i < first + count; i++) {
            byte[] key = phone.clone();
            key[0] = (byte) i;
            devices.add(new Device(key, i % 2 == 0, i + 1, "Same name", ""));
        }
        return new Reply(20, OK, OWNER, false, false, 0x100000001L, next, devices);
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
        state.accept(list, new Reply(8, OK, OWNER, false, false, 0x100000001L, END, java.util.List.of(disabled)));
        assertTrue(state.matchesChange(SET_ENABLED, hex(phone), 7, false));
        assertFalse(state.matchesChange(SET_ENABLED, hex(phone), 7, true));
        assertFalse(state.matchesChange(SET_ENABLED, hex(gate), 7, false));
        assertFalse(state.matchesChange(DELETE, hex(phone), 7, false));
        assertFalse(state.matchesChange(GRANT, hex(phone), 7, true));
        state.accept(list, new Reply(9, OK, OWNER, false, false, 0x100000001L, END, java.util.List.of(disabled)));
        assertFalse(state.matchesChange(SET_ENABLED, hex(phone), 8, false));
        state.accept(list, new Reply(9, OK, OWNER, false, false, 0x100000001L, END, java.util.List.of()));
        assertTrue(state.matchesChange(DELETE, hex(phone), 8, false));
        assertFalse(state.matchesChange(DELETE, hex(phone), 7, false));
        assertFalse(state.matchesChange(DELETE, hex(phone), 0, false));
        var added = new Device(phone, true, 10, "Alice", "");
        state.accept(list, new Reply(10, OK, OWNER, false, false, 0x100000001L, END, java.util.List.of(added)));
        assertTrue(state.matchesChange(GRANT, hex(phone), 9, true));
        assertFalse(state.matchesChange(DELETE, hex(phone), 8, false));
    }

    @Test public void sameRequestOpensExistingRecordUntilDeletedThenUsesNormalGrant() {
        var state = new AccessState();
        var list = list(id, gate, 0, 0);
        assertThrows(IllegalStateException.class, () -> state.review(enrollment));
        state.accept(list, ReplyDecoder.decode(list, bytes("listResponse")));
        assertEquals(AccessState.Review.EXISTING, state.review(enrollment));
        state.accept(list, ReplyDecoder.decode(list, bytes("disabledListResponse")));
        assertEquals(AccessState.Review.EXISTING, state.review(enrollment));
        assertFalse(state.find(hex(phone)).enabled());
        state.accept(list, new Reply(10, OK, OWNER, false, false, 0x100000001L, END, java.util.List.of()));
        assertEquals(AccessState.Review.ADD, state.review(enrollment));
        var again = grant(UUID.randomUUID(), gate, state.revision(), enrollment, "Alice", "2B");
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

    @Test public void onlyCompleteCapableOwnerRosterConfirmsLegacyChange() {
        AccessState state = new AccessState();
        Request query = list(id, gate, 0, 0);
        state.accept(query, ReplyDecoder.decode(query, bytes("listResponse")));
        assertFalse(state.canShowLegacy());
        assertFalse(state.matchesChange(SET_LEGACY, "", 6, false));
        byte[] frame = bytes("listResponse");
        frame[26] = 3;
        state.accept(query, ReplyDecoder.decode(query, frame));
        assertTrue(state.canShowLegacy());
        assertTrue(state.matchesChange(SET_LEGACY, "", 6, true));
        assertTrue(state.matchesChange(SET_LEGACY, "", 7, true));
        assertFalse(state.matchesChange(SET_LEGACY, "", 6, false));
        assertFalse(state.matchesChange(SET_LEGACY, "", 5, true));
        assertFalse(state.matchesChange(SET_LEGACY, hex(phone), 6, true));
        state.clear();
        assertFalse(state.canShowLegacy());
        assertFalse(state.grace());
        state.accept(query, new Reply(7, OK, OWNER, false, true, 0x100000001L, 1, java.util.List.of()));
        assertFalse(state.canShowLegacy());
        assertThrows(IllegalArgumentException.class, () -> state.accept(list(id, gate, 7, 1),
                new Reply(7, OK, OWNER, false, false, 0x100000001L, END, java.util.List.of())));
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

    @Test public void movementRequiresAReceiptAndStatusDoesNot() {
        assertFalse(status(id, gate).needsReceipt());
        assertTrue(ped(id, gate, 0x200000001L).needsReceipt());
    }
}
