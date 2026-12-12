package com.newhaven.gate.core.presentation;

import static com.newhaven.gate.core.domain.Access.*;

import com.newhaven.gate.core.domain.AccessState;
import com.newhaven.gate.core.domain.Journal;

public final class AccessPresentation {
    public static final int UNKNOWN = -1;

    static String confirmation(int role, java.util.Date now) {
        String label = role == OWNER ? "Owner" : role == DISABLED ? "Access disabled" : "Pedestrian access";
        return label + " · " + java.text.DateFormat.getDateTimeInstance().format(now);
    }

    public static int knownRole(Journal journal) {
        return journal.role(previousRole(journal.confirmation()));
    }

    public static String roleLabel(Journal journal) {
        return switch (knownRole(journal)) {
            case OWNER -> "Admin";
            case TENANT -> "Tenant";
            case DISABLED -> "Disabled";
            case NONE -> "New phone";
            default -> "Unchecked";
        };
    }

    public static String lastConfirmed(Journal journal) {
        String previous = journal.confirmation().replace("Owner · ", "Admin · ")
                .replace("Pedestrian access · ", "Tenant · ");
        return previous.isEmpty() ? "" : "Last confirmed · " + previous;
    }

    static int previousRole(String confirmed) {
        if (confirmed.startsWith("Owner · ")) return OWNER;
        if (confirmed.startsWith("Pedestrian access · ")) return TENANT;
        if (confirmed.startsWith("Access disabled · ")) return DISABLED;
        return UNKNOWN;
    }

    public static boolean showSetup(int role) { return role == UNKNOWN || role == NONE || role == OWNER; }

    public static boolean canReplaceKey(AccessState state, int pending, boolean busy) {
        return !state.owner() && pending == 0 && !busy;
    }

    public static boolean warnMovement(int pending, int inFlight) {
        return pending == PED && inFlight != PED;
    }

    public static boolean canMove(AccessState state, int pending, int wait) {
        return state.canPulse() && pending == 0 && wait == 0;
    }

    public static int waitSeconds(long until, long now) {
        return (int) Math.max(0, (until - now + 999) / 1000);
    }

    public static boolean canGrant(String label, boolean confirmed) {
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

    public static String pendingWarning(Journal journal) {
        return journal.pending() == SET_LEGACY
                ? "Legacy " + (journal.desiredEnabled() ? "On" : "Off") +
                " unconfirmed. Older apps may still have access." : uncertain(journal.pending());
    }

    public static String uncertain(int operation) {
        return operation == PED
                ? "Delivery uncertain. Check the gate before making another request."
                : "Change unconfirmed · Refresh devices";
    }

    private AccessPresentation() {}
}
