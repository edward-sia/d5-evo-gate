package com.newhaven.gate;

import static com.newhaven.gate.AccessProtocol.*;

final class AccessPresentation {
    static final int UNKNOWN = -1;

    // Upgrade hint from the original v2 UI. Only AccessState carries authority.
    static int previousRole(String confirmed) {
        if (confirmed.startsWith("Owner · ")) return OWNER;
        if (confirmed.startsWith("Pedestrian access · ")) return TENANT;
        if (confirmed.startsWith("Access disabled · ")) return DISABLED;
        return UNKNOWN;
    }

    static boolean showSetup(int role) { return role == UNKNOWN || role == NONE || role == OWNER; }

    // A retired Admin may disconnect before the gate can return a new role.
    static boolean canReplaceKey(AccessState state, int pending, boolean busy) {
        return !state.owner() && pending == 0 && !busy;
    }

    static boolean warnMovement(int pending, int inFlight) {
        return pending == PED && inFlight != PED;
    }

    static boolean canMove(AccessState state, int pending, int wait) {
        return state.canPulse() && pending == 0 && wait == 0;
    }

    static int waitSeconds(long until, long now) {
        return (int) Math.max(0, (until - now + 999) / 1000);
    }

    static boolean canGrant(String label, boolean confirmed) {
        return confirmed && !label.trim().isEmpty();
    }

    private AccessPresentation() {}
}
