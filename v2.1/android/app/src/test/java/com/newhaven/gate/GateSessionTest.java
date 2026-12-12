package com.newhaven.gate;

import static com.newhaven.gate.AccessProtocol.*;
import static org.junit.Assert.*;

import android.content.SharedPreferences;
import java.lang.reflect.Proxy;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import org.junit.Test;

public class GateSessionTest extends WireFixture {
    private final Map<String, Object> storage = new HashMap<>();
    private final GateSession session = new GateSession();
    private final AccessJournal journal = new AccessJournal((SharedPreferences) Proxy.newProxyInstance(
            getClass().getClassLoader(), new Class<?>[]{SharedPreferences.class, SharedPreferences.Editor.class},
            (proxy, method, args) -> switch (method.getName()) {
                case "edit" -> proxy;
                case "getString", "getLong", "getBoolean", "getInt" -> storage.getOrDefault(args[0], args[1]);
                case "putString", "putLong", "putBoolean", "putInt" -> {
                    storage.put((String) args[0], args[1]);
                    yield proxy;
                }
                case "remove" -> {
                    storage.remove(args[0]);
                    yield proxy;
                }
                case "commit" -> true;
                case "apply" -> null;
                default -> throw new AssertionError(method);
            }));

    private Request deliver(Request request, Reply reply) {
        return session.complete(request, reply, "Connection lost", reply == null, journal, gate, () -> 1000L);
    }

    @Test public void historicalOwnerHintGivesNoLiveAccessAndDenialClearsIt() {
        storage.put("confirmed", "Owner · Yesterday");
        assertEquals(OWNER, journal.knownRole());
        assertEquals("Last confirmed · Admin · Yesterday", journal.lastConfirmed());
        assertFalse(session.state.owner());
        assertFalse(session.state.canPulse());
        deliver(status(id, gate), new Reply(0, DENIED, NONE, 0, 0, END, List.of()));
        assertEquals(NONE, journal.knownRole());
        assertFalse(storage.containsKey("confirmed"));
        assertEquals(Page.HOME, session.page);
        assertEquals("Access unavailable · Ask your Admin", session.notice);
    }

    @Test public void pendingDisableRestoresOnlyAfterMatchingReadback() {
        storage.putAll(Map.of("pending", SET_ENABLED, "target", hex(phone),
                "baseRevision", 7L, "desiredEnabled", false));
        Request query = deliver(status(id, gate), new Reply(8, OK, OWNER, 0, 0x100000001L, END, List.of()));
        assertEquals(LIST, query.operation());
        assertTrue(journal.pendingMutation());
        var disabled = new Device(phone, false, 8, "Alex", "3");
        assertNull(deliver(query, new Reply(8, OK, OWNER, 0, 0x100000001L, END, List.of(disabled))));
        assertEquals(Page.DEVICE, session.page);
        assertEquals(hex(phone), session.selected);
        for (String key : List.of("pending", "target", "baseRevision", "desiredEnabled"))
            assertFalse(storage.containsKey(key));
    }

    @Test public void lostMovementReplyRequiresAcknowledgementAndSuccessStartsCountdown() {
        Request move = ped(id, gate, 0x200000001L);
        assertTrue(journal.record(move));
        assertEquals(Map.of("pending", PED, "target", "", "baseRevision", 0L, "desiredEnabled", false), storage);
        assertNull(deliver(move, null));
        assertFalse(session.state.canPulse());
        assertTrue(AccessPresentation.warnMovement(journal.pending(), 0));
        assertEquals(0, session.waitUntil);
        journal.clearPending();
        assertTrue(journal.record(move));
        assertNull(deliver(move, move.decode(bytes("pedResponse"))));
        assertEquals(0, journal.pending());
        assertEquals(6000, session.waitUntil);
        assertEquals("Request accepted", session.notice);
    }

    @Test public void successfulGrantRequiresFreshRosterAndFurtherRevisionDoesNotConfirm() {
        Request add = grant(id, gate, 7, enrollment, "Alex", "");
        assertTrue(journal.record(add));
        Request query = deliver(add, add.decode(bytes("grantResponse")));
        assertEquals(LIST, query.operation());
        assertEquals(GRANT, journal.pending());
        assertEquals("Checking devices…", session.notice);
        deliver(query, new Reply(9, OK, OWNER, 0, 0x100000001L, END, List.of()));
        assertEquals(GRANT, journal.pending());
        assertEquals("Request ABF178DBF354 · Absent", session.notice);
    }

    @Test public void cancellingDuringReadbackDropsCurrentRightsButKeepsReminder() {
        var query = list(id, gate, 0, 0);
        deliver(query, query.decode(bytes("listResponse")));
        assertTrue(session.state.owner());
        session.selected = hex(phone);
        session.updatingDevice = session.state.find(session.selected);
        assertTrue(journal.record(setEnabled(id, gate, session.state.revision, phone, false)));
        session.resetSelection();
        session.cancelled();
        assertNull(session.selected);
        assertNull(session.updatingDevice);
        assertFalse(session.state.complete());
        assertFalse(session.state.owner());
        assertEquals(Page.HOME, session.page);
        assertEquals("Connection cancelled.", session.notice);
        assertEquals(SET_ENABLED, journal.pending());
    }

    @Test public void disabledStatusDropsReviewAndBackgroundClearsConfirmation() {
        session.draft = enrollment;
        session.senderConfirmed = true;
        deliver(status(id, gate), new Reply(3, OK, DISABLED, 0, 0, END, List.of()));
        assertNull(session.draft);
        assertEquals("Disabled", journal.roleLabel());
        assertFalse(session.state.canPulse());
        for (Page page : Page.values()) {
            session.page = page;
            session.senderConfirmed = true;
            session.stopped();
            assertFalse(session.senderConfirmed);
            assertEquals(page == Page.SETUP || page == Page.REQUEST ? page : Page.HOME, session.page);
        }
        assertEquals(Page.PHONE, Page.REQUEST.parent(Page.PHONE));
        assertEquals(Page.HOME, Page.REQUEST.parent(Page.HOME));
        assertEquals(Page.SETTINGS, Page.LEGACY.parent(Page.HOME));
    }
}
