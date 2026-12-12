package com.newhaven.gate.core.presentation;

import static com.newhaven.gate.core.domain.Access.*;
import static org.junit.Assert.*;

import android.content.SharedPreferences;
import com.newhaven.gate.core.data.AccessJournal;
import com.newhaven.gate.core.domain.GateAccess;
import com.newhaven.gate.core.protocol.ReplyDecoder;
import com.newhaven.gate.core.protocol.WireFixture;
import com.newhaven.gate.navigation.Page;
import java.lang.reflect.Proxy;
import java.util.Date;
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
        return session.complete(request, new GateAccess.Outcome(reply, "Connection lost", reply == null),
                journal, gate, () -> 1000L, () -> new Date(0));
    }

    @Test public void historicalOwnerHintGivesNoLiveAccessAndDenialClearsIt() {
        storage.put("confirmed", "Owner · Yesterday");
        assertEquals(OWNER, AccessPresentation.knownRole(journal));
        assertEquals("Last confirmed · Admin · Yesterday", AccessPresentation.lastConfirmed(journal));
        assertFalse(session.state().owner());
        assertFalse(session.state().canPulse());
        deliver(status(id, gate), new Reply(0, DENIED, NONE, false, false, 0, END, List.of()));
        assertEquals(NONE, AccessPresentation.knownRole(journal));
        assertFalse(storage.containsKey("confirmed"));
        assertEquals(Page.HOME, session.page());
        assertEquals("Access unavailable · Ask your Admin", session.notice());
    }

    @Test public void pendingDisableRestoresOnlyAfterMatchingReadback() {
        storage.putAll(Map.of("pending", SET_ENABLED, "target", hex(phone),
                "baseRevision", 7L, "desiredEnabled", false));
        Request query = deliver(status(id, gate), new Reply(8, OK, OWNER, false, false, 0x100000001L, END, List.of()));
        assertEquals(LIST, query.operation());
        assertTrue(changesAccess(journal.pending()));
        var disabled = new Device(phone, false, 8, "Alex", "3");
        assertNull(deliver(query, new Reply(8, OK, OWNER, false, false, 0x100000001L, END, List.of(disabled))));
        assertEquals(Page.DEVICE, session.page());
        assertEquals(hex(phone), session.selected());
        for (String key : List.of("pending", "target", "baseRevision", "desiredEnabled"))
            assertFalse(storage.containsKey(key));
    }

    @Test public void lostMovementReplyRequiresAcknowledgementAndSuccessStartsCountdown() {
        Request move = ped(id, gate, 0x200000001L);
        assertTrue(journal.record(move));
        assertEquals(Map.of("pending", PED, "target", "", "baseRevision", 0L, "desiredEnabled", false), storage);
        assertNull(deliver(move, null));
        assertFalse(session.state().canPulse());
        assertTrue(AccessPresentation.warnMovement(journal.pending(), 0));
        assertEquals(0, session.waitUntil());
        journal.clearPending();
        assertTrue(journal.record(move));
        assertNull(deliver(move, ReplyDecoder.decode(move, bytes("pedResponse"))));
        assertEquals(0, journal.pending());
        assertEquals(6000, session.waitUntil());
        assertEquals("Request accepted", session.notice());
    }

    @Test public void storageErrorsAndUncertainChangesSurviveButUnsentRequestsClear() {
        var change = setEnabled(id, gate, 7, phone, false);
        assertTrue(journal.record(change));
        deliver(change, null);
        assertEquals(SET_ENABLED, journal.pending());
        assertEquals(hex(phone), journal.target());
        deliver(change, new Reply(7, STORAGE, OWNER, true, false, 0, END, List.of()));
        assertTrue(journal.legacy());
        assertEquals(SET_ENABLED, journal.pending());
        session.complete(change, new GateAccess.Outcome(null, "not sent", false), journal, gate,
                () -> 1000L, () -> new Date(0));
        assertEquals(0, journal.pending());
        assertEquals("", journal.target());
        assertTrue(journal.record(change));
        deliver(change, new Reply(7, REVOKED, NONE, false, false, 0, END, List.of()));
        assertEquals(0, journal.pending());
        assertEquals(NONE, AccessPresentation.knownRole(journal));
    }

    @Test public void storedLabelsRemainCompatibleWithHistoricalRoleFallback() {
        String[] stored = {"", "Pedestrian access", "Owner", "Access disabled"};
        String[] displayed = {"", "Tenant", "Admin", "Access disabled"};
        for (int role : new int[]{OWNER, TENANT, DISABLED}) {
            deliver(status(id, gate), new Reply(7, OK, role, false, false, role == DISABLED ? 0 : 0x100000001L, END, List.of()));
            assertEquals(stored[role] + " · " + java.text.DateFormat.getDateTimeInstance().format(new Date(0)),
                    journal.confirmation());
            storage.remove("role");
            assertEquals(role, AccessPresentation.knownRole(journal));
            assertTrue(AccessPresentation.lastConfirmed(journal).startsWith("Last confirmed · " + displayed[role] + " · "));
        }
    }

    @Test public void legacyWarningSurvivesUntilMatchingOwnerReadback() {
        Request change = setLegacy(id, gate, 7, true);
        assertTrue(journal.record(change));
        deliver(change, null);
        assertEquals("Legacy On unconfirmed. Older apps may still have access.",
                AccessPresentation.pendingWarning(journal));
        Request query = deliver(status(id, gate), new Reply(8, OK, OWNER, true, true, 0x100000001L, END, List.of()));
        assertEquals(SET_LEGACY, journal.pending());
        deliver(query, new Reply(8, OK, OWNER, true, true, 0x100000001L, END, List.of()));
        assertEquals(Page.LEGACY, session.page());
        assertEquals(0, journal.pending());
        assertTrue(journal.legacy());
        assertEquals("", session.notice());
    }

    @Test public void successfulGrantRequiresFreshRosterAndFurtherRevisionDoesNotConfirm() {
        Request add = grant(id, gate, 7, enrollment, "Alex", "");
        assertTrue(journal.record(add));
        Request query = deliver(add, ReplyDecoder.decode(add, bytes("grantResponse")));
        assertEquals(LIST, query.operation());
        assertEquals(GRANT, journal.pending());
        assertEquals("Checking devices…", session.notice());
        deliver(query, new Reply(9, OK, OWNER, false, false, 0x100000001L, END, List.of()));
        assertEquals(GRANT, journal.pending());
        assertEquals("Request ABF178DBF354 · Absent", session.notice());
    }

    @Test public void cancellingDuringReadbackDropsCurrentRightsButKeepsReminder() {
        var query = list(id, gate, 0, 0);
        deliver(query, ReplyDecoder.decode(query, bytes("listResponse")));
        assertTrue(session.state().owner());
        session.select(session.state().find(hex(phone)));
        session.updating(session.state().find(session.selected()));
        assertTrue(journal.record(setEnabled(id, gate, session.state().revision(), phone, false)));
        session.resetSelection();
        session.cancelled();
        assertNull(session.selected());
        assertNull(session.updatingDevice());
        assertFalse(session.state().complete());
        assertFalse(session.state().owner());
        assertEquals(Page.HOME, session.page());
        assertEquals("Connection cancelled.", session.notice());
        assertEquals(SET_ENABLED, journal.pending());
    }

    @Test public void disabledStatusDropsReviewAndBackgroundClearsConfirmation() {
        session.imported(enrollment);
        session.confirmSender(true);
        deliver(status(id, gate), new Reply(3, OK, DISABLED, false, false, 0, END, List.of()));
        assertNull(session.draft());
        assertEquals("Disabled", AccessPresentation.roleLabel(journal));
        assertFalse(session.state().canPulse());
        for (Page page : Page.values()) {
            session.navigate(page);
            session.confirmSender(true);
            session.stopped();
            assertFalse(session.senderConfirmed());
            assertEquals(page == Page.SETUP || page == Page.REQUEST ? page : Page.HOME, session.page());
        }
        assertEquals(Page.PHONE, Page.REQUEST.parent(Page.PHONE));
        assertEquals(Page.HOME, Page.REQUEST.parent(Page.HOME));
        assertEquals(Page.SETTINGS, Page.LEGACY.parent(Page.HOME));
    }
}
