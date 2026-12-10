package com.newhaven.gate;

import static com.newhaven.gate.AccessProtocol.*;
import static org.junit.Assert.*;
import org.junit.Test;

public class AccessPresentationTest {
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
        state.role = OWNER;
        assertFalse(AccessPresentation.canMove(state, 0, 0));
        state.token = 0x100000001L;
        assertTrue(AccessPresentation.canMove(state, 0, 0));
        assertFalse(AccessPresentation.canMove(state, 0, 1));
        assertFalse(AccessPresentation.canMove(state, PED, 0));
        assertFalse(AccessPresentation.canMove(state, SET_ENABLED, 0));
        state.clear();
        assertFalse(AccessPresentation.canMove(state, 0, 0));
    }

    @Test public void replacementDependsOnVerifiedRoleAndOutstandingWork() {
        AccessState state = new AccessState();
        state.role = OWNER;
        assertFalse(AccessPresentation.canReplaceKey(state, 0, false));
        // A former Admin can lose the connection before receiving a new role.
        state.clear();
        assertTrue(AccessPresentation.canReplaceKey(state, 0, false));
        assertFalse(AccessPresentation.canReplaceKey(state, 0, true));
        assertFalse(AccessPresentation.canReplaceKey(state, PED, false));
        assertFalse(AccessPresentation.canReplaceKey(state, SET_ENABLED, false));
        state.role = TENANT;
        assertTrue(AccessPresentation.canReplaceKey(state, 0, false));
        state.role = DISABLED;
        assertTrue(AccessPresentation.canReplaceKey(state, 0, false));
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
