package com.newhaven.gate.core.data;

import static com.newhaven.gate.core.domain.Access.*;

import android.content.SharedPreferences;
import com.newhaven.gate.core.domain.Journal;

public final class AccessJournal implements Journal {
    private final SharedPreferences prefs;

    public AccessJournal(SharedPreferences prefs) { this.prefs = prefs; }

    public boolean record(Request request) {
        return prefs.edit().putInt("pending", request.operation())
                .putString("target", request.target() == null ? "" : hex(request.target()))
                .putLong("baseRevision", request.revision())
                .putBoolean("desiredEnabled", request.desiredEnabled()).commit();
    }

    public void rememberLegacy() { prefs.edit().putBoolean("legacy", true).apply(); }

    public void forgetConfirmation(int role) {
        prefs.edit().remove("confirmed").putInt("role", role).apply();
    }

    public void confirm(int role, String label, boolean legacy) {
        prefs.edit().putInt("role", role).putString("confirmed", label).putBoolean("legacy", legacy).apply();
    }

    public String confirmation() { return prefs.getString("confirmed", ""); }
    public int role(int fallback) { return prefs.getInt("role", fallback); }
    public int pending() { return prefs.getInt("pending", 0); }
    public boolean legacy() { return prefs.getBoolean("legacy", false); }
    public boolean desiredEnabled() { return prefs.getBoolean("desiredEnabled", false); }
    public String target() { return prefs.getString("target", ""); }
    public long baseRevision() { return prefs.getLong("baseRevision", 0); }

    public void clearPending() {
        prefs.edit().remove("pending").remove("target").remove("baseRevision").remove("desiredEnabled").apply();
    }
}
