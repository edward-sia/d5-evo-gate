package com.newhaven.gate;

import static com.newhaven.gate.AccessProtocol.*;

final class AccessPresentation {
    static final int UNKNOWN = -1;

    static int previousRole(String confirmed) {
        if (confirmed.startsWith("Owner · ")) return OWNER;
        if (confirmed.startsWith("Pedestrian access · ")) return TENANT;
        if (confirmed.startsWith("Access disabled · ")) return DISABLED;
        return UNKNOWN;
    }

    static boolean showSetup(int role) { return role == UNKNOWN || role == NONE || role == OWNER; }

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

    static String resultMessage(int result) {
        return switch (result) {
            case DENIED -> "Access unavailable · Ask your Admin";
            case STALE -> "Access changed · Check access again";
            case INVALID -> "Invalid request";
            case FULL -> "Capacity reached";
            case REVOKED -> "Key unavailable";
            case BUSY -> "Gate busy · Check gate";
            case STORAGE -> "Storage error · Check access";
            case CONFLICT -> "Conflict · Check access";
            default -> "Unexpected gate response";
        };
    }

    static String uncertain(int operation) {
        return operation == PED
                ? "Delivery uncertain. Check the gate before making another request."
                : "Change unconfirmed · Refresh devices";
    }

    private AccessPresentation() {}
}
