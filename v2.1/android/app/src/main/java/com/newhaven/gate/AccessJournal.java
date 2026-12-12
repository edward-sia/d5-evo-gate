package com.newhaven.gate;

import static com.newhaven.gate.AccessProtocol.*;

import android.content.SharedPreferences;
import java.util.Date;

final class AccessJournal implements GateSession.Journal {
    private final SharedPreferences prefs;

    AccessJournal(SharedPreferences prefs) { this.prefs = prefs; }

    public boolean record(Request request) {
        return prefs.edit().putInt("pending", request.operation())
                .putString("target", request.target() == null ? "" : hex(request.target()))
                .putLong("baseRevision", request.revision())
                .putBoolean("desiredEnabled", request.desiredEnabled()).commit();
    }

    public void received(Request request, Reply reply, boolean uncertain) {
        boolean awaitingRoster = request.changesAccess() && reply != null && reply.result() == OK;
        boolean storageUnknown = reply != null && reply.result() == STORAGE;
        if (request.needsReceipt() && !uncertain && !awaitingRoster && !storageUnknown)
            clearPending();
    }

    public void rejected(Reply reply) {
        if (reply != null && reply.grace()) prefs.edit().putBoolean("legacy", true).apply();
        if (reply != null && (reply.result() == DENIED || reply.result() == REVOKED))
            prefs.edit().remove("confirmed").putInt("role", reply.role()).apply();
    }

    public void confirmed(AccessState state) {
        String role = state.owner() ? "Owner" : state.role == DISABLED ? "Access disabled" : "Pedestrian access";
        prefs.edit().putInt("role", state.role).putString("confirmed", role + " · " + java.text.DateFormat.getDateTimeInstance().format(new Date()))
                .putBoolean("legacy", state.grace).apply();
    }

    public boolean legacy() { return prefs.getBoolean("legacy", false); }
    public boolean desiredEnabled() { return prefs.getBoolean("desiredEnabled", false); }
    public String target() { return prefs.getString("target", ""); }
    public long baseRevision() { return prefs.getLong("baseRevision", 0); }

    public void clearPending() {
        prefs.edit().remove("pending").remove("target").remove("baseRevision").remove("desiredEnabled").apply();
    }

    public boolean pendingMutation() {
        int pending = pending();
        return pending == GRANT || pending == DELETE || pending == SET_ENABLED || pending == SET_LEGACY;
    }

    public int pending() { return prefs.getInt("pending", 0); }

    public int knownRole() {
        return prefs.getInt("role", AccessPresentation.previousRole(prefs.getString("confirmed", "")));
    }

    public String roleLabel() {
        return switch (knownRole()) {
            case OWNER -> "Admin";
            case TENANT -> "Tenant";
            case DISABLED -> "Disabled";
            case NONE -> "New phone";
            default -> "Unchecked";
        };
    }

    public String lastConfirmed() {
        String previous = prefs.getString("confirmed", "").replace("Owner · ", "Admin · ")
                .replace("Pedestrian access · ", "Tenant · ");
        return previous.isEmpty() ? "" : "Last confirmed · " + previous;
    }
}
