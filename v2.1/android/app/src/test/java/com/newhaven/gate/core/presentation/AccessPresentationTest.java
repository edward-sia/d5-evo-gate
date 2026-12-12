package com.newhaven.gate.core.presentation;

import static com.newhaven.gate.core.domain.Access.*;
import static org.junit.Assert.*;

import com.newhaven.gate.core.domain.AccessState;
import org.junit.Test;

public class AccessPresentationTest {
    private static void accept(AccessState state, int role, long token) {
        state.accept(status(java.util.UUID.randomUUID(), new byte[32]),
                new Reply(1, OK, role, false, false, token, END, java.util.List.of()));
    }

    @Test public void oldInstallHintsHideRecoveryForBothKindsOfTenant() {
        assertEquals(TENANT, AccessPresentation.previousRole("Pedestrian access · yesterday"));
        assertEquals(DISABLED, AccessPresentation.previousRole("Access disabled · yesterday"));
        assertEquals(OWNER, AccessPresentation.previousRole("Owner · yesterday"));
        assertEquals(AccessPresentation.UNKNOWN, AccessPresentation.previousRole(""));
        assertFalse(AccessPresentation.showSetup(TENANT));
        assertFalse(AccessPresentation.showSetup(DISABLED));
        assertTrue(AccessPresentation.showSetup(OWNER));
        assertTrue(AccessPresentation.showSetup(NONE));
        assertTrue(AccessPresentation.showSetup(AccessPresentation.UNKNOWN));
    }

    @Test public void rememberedRolesCannotMoveAndRemindersBlockMovement() {
        AccessState state = new AccessState();
        assertFalse(AccessPresentation.canMove(state, 0, 0));
        accept(state, OWNER, 0);
        assertFalse(AccessPresentation.canMove(state, 0, 0));
        accept(state, OWNER, 0x100000001L);
        assertTrue(AccessPresentation.canMove(state, 0, 0));
        assertFalse(AccessPresentation.canMove(state, 0, 1));
        assertFalse(AccessPresentation.canMove(state, PED, 0));
        assertFalse(AccessPresentation.canMove(state, SET_ENABLED, 0));
        state.clear();
        assertFalse(AccessPresentation.canMove(state, 0, 0));
    }

    @Test public void replacementDependsOnVerifiedRoleAndOutstandingWork() {
        AccessState state = new AccessState();
        accept(state, OWNER, 0);
        assertFalse(AccessPresentation.canReplaceKey(state, 0, false));
        state.clear();
        assertTrue(AccessPresentation.canReplaceKey(state, 0, false));
        assertFalse(AccessPresentation.canReplaceKey(state, 0, true));
        assertFalse(AccessPresentation.canReplaceKey(state, PED, false));
        assertFalse(AccessPresentation.canReplaceKey(state, SET_ENABLED, false));
        accept(state, TENANT, 0x100000001L);
        assertTrue(AccessPresentation.canReplaceKey(state, 0, false));
        accept(state, DISABLED, 0);
        assertTrue(AccessPresentation.canReplaceKey(state, 0, false));
    }

    @Test public void movementAndChangesShowDifferentRecoveryInstructions() {
        assertTrue(AccessPresentation.uncertain(PED).contains("Check the gate"));
        assertTrue(AccessPresentation.uncertain(DELETE).contains("Refresh devices"));
    }

    @Test public void unrelatedReadsCannotHideUncertainMovement() {
        assertTrue(AccessPresentation.warnMovement(PED, 0));
        assertTrue(AccessPresentation.warnMovement(PED, STATUS));
        assertTrue(AccessPresentation.warnMovement(PED, LIST));
        assertFalse(AccessPresentation.warnMovement(PED, PED));
        assertFalse(AccessPresentation.warnMovement(SET_ENABLED, LIST));
    }

    @Test public void localWaitRoundsUpAndExpires() {
        assertEquals(5, AccessPresentation.waitSeconds(5500, 500));
        assertEquals(1, AccessPresentation.waitSeconds(5500, 5499));
        assertEquals(0, AccessPresentation.waitSeconds(5500, 5500));
        assertEquals(0, AccessPresentation.waitSeconds(5500, 7600));
    }

    @Test public void reviewRequiresNamedPhoneAndSenderConfirmation() {
        assertFalse(AccessPresentation.canGrant("Alex", false));
        assertFalse(AccessPresentation.canGrant("  ", true));
        assertTrue(AccessPresentation.canGrant("Alex", true));
    }
}
