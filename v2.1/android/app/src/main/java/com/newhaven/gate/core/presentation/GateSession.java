package com.newhaven.gate.core.presentation;

import static com.newhaven.gate.core.domain.Access.*;

import com.newhaven.gate.core.domain.AccessState;
import com.newhaven.gate.core.domain.GateAccess;
import com.newhaven.gate.core.domain.Journal;
import com.newhaven.gate.navigation.Page;
import java.util.Date;
import java.util.UUID;
import java.util.function.LongSupplier;
import java.util.function.Supplier;

public final class GateSession {
    private final AccessState state = new AccessState();
    private Page page = Page.HOME;
    private String notice = "";
    private String selected;
    private String draftQR, draftLabel = "", draftUnit = "";
    private Enrollment draft;
    private Page codeOrigin = Page.HOME, listDestination = Page.DEVICES;
    private Device updatingDevice;
    private boolean senderConfirmed;
    private long waitUntil;

    public AccessState state() { return state; }
    public Page page() { return page; }
    public String notice() { return notice; }
    public String selected() { return selected; }
    public Device updatingDevice() { return updatingDevice; }
    public String draftQR() { return draftQR; }
    public String draftLabel() { return draftLabel; }
    public String draftUnit() { return draftUnit; }
    public Enrollment draft() { return draft; }
    public boolean senderConfirmed() { return senderConfirmed; }
    public long waitUntil() { return waitUntil; }

    public void navigate(Page next) { page = next; }
    public void show(String message) { notice = message; }
    public void select(Device device) { selected = hex(device.id()); }
    public void updating(Device device) { updatingDevice = device; }
    public void confirmSender(boolean confirmed) { senderConfirmed = confirmed; }
    public void saveQR(String value) { draftQR = value; }

    public void editDraft(String label, String unit) {
        draftLabel = label;
        draftUnit = unit;
    }

    public void restore(String qr, String label, String unit, long until) {
        draftQR = qr;
        editDraft(label, unit);
        waitUntil = until;
    }

    public void imported(Enrollment request) {
        draft = request;
        senderConfirmed = false;
        page = Page.HOME;
    }

    public void openCode() {
        codeOrigin = page;
        page = Page.REQUEST;
    }

    public void clearDraft() {
        senderConfirmed = false;
        draft = null;
        draftQR = null;
        draftLabel = draftUnit = "";
    }

    public Page parent() { return page.parent(codeOrigin); }

    public void cancelled() {
        state.clear();
        page = Page.HOME;
        notice = "Connection cancelled.";
    }

    public void stopped() {
        senderConfirmed = false;
        updatingDevice = null;
        if (page != Page.REQUEST && page != Page.SETUP) page = Page.HOME;
        notice = "";
    }

    public void resetSelection() {
        selected = null;
        updatingDevice = null;
    }

    public Request loadList(Page destination, byte[] gateId) {
        if (!state.owner()) return null;
        listDestination = destination;
        if (updatingDevice == null) page = destination;
        return list(UUID.randomUUID(), gateId, 0, 0);
    }

    public Request complete(Request request, GateAccess.Outcome outcome, Journal journal,
                            byte[] gateId, LongSupplier elapsed, Supplier<Date> now) {
        Reply reply = outcome.receipt();
        boolean awaitingRoster = request.changesAccess() && reply != null && reply.result() == OK;
        boolean storageUnknown = reply != null && reply.result() == STORAGE;
        if (request.needsReceipt() && !outcome.uncertain() && !awaitingRoster && !storageUnknown)
            journal.clearPending();

        if (reply == null || reply.result() != OK) {
            state.clear();
            page = updatingDevice != null && changesAccess(journal.pending()) ? Page.DEVICE : Page.HOME;
            if (page == Page.HOME) updatingDevice = null;
            if (reply != null && reply.grace()) journal.rememberLegacy();
            if (reply != null && (reply.result() == DENIED || reply.result() == REVOKED))
                journal.forgetConfirmation(reply.role());
            notice = reply == null ? outcome.error() : AccessPresentation.resultMessage(reply.result());
            return null;
        }
        try {
            state.accept(request, reply);
        } catch (IllegalArgumentException error) {
            state.clear();
            page = Page.HOME;
            notice = error.getMessage();
            return null;
        }
        journal.confirm(state.role(), AccessPresentation.confirmation(state.role(), now.get()), state.grace());
        switch (request.operation()) {
            case STATUS -> {
                notice = "";
                if (state.owner() && (draft != null || changesAccess(journal.pending()))) return loadList(Page.DEVICES, gateId);
                if (!state.owner()) clearDraft();
            }
            case PED -> {
                waitUntil = elapsed.getAsLong() + 5000;
                notice = "Request accepted";
            }
            case LIST -> {
                if (!state.complete()) return list(UUID.randomUUID(), gateId, state.revision(), state.cursor());
                page = listDestination;
                updatingDevice = null;
                notice = "";
                if (changesAccess(journal.pending())) reconcile(journal);
                if (draft != null) review();
            }
            case GRANT, DELETE, SET_ENABLED, SET_LEGACY -> {
                clearDraft();
                notice = "Checking devices…";
                return loadList(request.operation() == SET_LEGACY ? Page.LEGACY : Page.DEVICES, gateId);
            }
            default -> throw new IllegalStateException("Unknown operation");
        }
        return null;
    }

    private void reconcile(Journal journal) {
        int operation = journal.pending();
        String target = journal.target();
        boolean matches = state.matchesChange(operation, target, journal.baseRevision(), journal.desiredEnabled());
        if (operation == SET_LEGACY) {
            page = state.canShowLegacy() ? Page.LEGACY : Page.SETTINGS;
            notice = state.canShowLegacy() ? "" : "Legacy control unavailable";
        } else {
            Device current = state.find(target);
            if (operation == SET_ENABLED && current != null) {
                selected = target;
                page = Page.DEVICE;
            }
            String status = current == null ? "Absent" : current.enabled() ? "Enabled" : "Disabled";
            notice = target.length() == 64 ? "Request " + target.substring(0, 12) + " · " + status
                    : "Check current devices";
        }
        if (matches) {
            journal.clearPending();
            notice = switch (operation) {
                case GRANT -> "Access granted";
                case DELETE -> "Device deleted";
                default -> "";
            };
        }
        clearDraft();
    }

    private void review() {
        switch (state.review(draft)) {
            case ADD -> page = Page.REVIEW;
            case EXISTING -> {
                selected = hex(draft.id());
                clearDraft();
                page = Page.DEVICE;
            }
            case FULL -> {
                clearDraft();
                notice = "Device list full · Delete a device first";
            }
        }
    }
}
