package com.newhaven.gate;

import static com.newhaven.gate.AccessProtocol.*;

import java.util.UUID;
import java.util.function.LongSupplier;

final class GateSession {
    interface Journal {
        void received(Request request, Reply reply, boolean uncertain);
        void rejected(Reply reply);
        void confirmed(AccessState state);
        void clearPending();
        boolean pendingMutation();
        int pending();
        String target();
        long baseRevision();
        boolean desiredEnabled();
    }

    final AccessState state = new AccessState();
    Page page = Page.HOME;
    String notice = "";
    String selected;
    String draftQR, draftLabel = "", draftUnit = "";
    Enrollment draft;
    Page codeOrigin = Page.HOME, listDestination = Page.DEVICES;
    Device updatingDevice;
    boolean senderConfirmed;
    long waitUntil;

    void clearDraft() {
        senderConfirmed = false;
        draft = null;
        draftQR = null;
        draftLabel = draftUnit = "";
    }

    Page parent() { return page.parent(codeOrigin); }

    void cancelled() {
        state.clear();
        page = Page.HOME;
        notice = "Connection cancelled.";
    }

    void stopped() {
        senderConfirmed = false;
        updatingDevice = null;
        if (page != Page.REQUEST && page != Page.SETUP) page = Page.HOME;
        notice = "";
    }

    void resetSelection() {
        selected = null;
        updatingDevice = null;
    }

    Request loadList(Page destination, byte[] gateId) {
        if (!state.owner()) return null;
        listDestination = destination;
        if (updatingDevice == null) page = destination;
        return list(UUID.randomUUID(), gateId, 0, 0);
    }

    Request complete(Request request, Reply reply, String errorMessage, boolean uncertain,
                     Journal journal, byte[] gateId, LongSupplier clock) {
        journal.received(request, reply, uncertain);
        if (reply == null || reply.result() != OK) {
            state.clear();
            page = updatingDevice != null && journal.pendingMutation() ? Page.DEVICE : Page.HOME;
            if (page == Page.HOME) updatingDevice = null;
            journal.rejected(reply);
            notice = reply == null ? errorMessage : AccessPresentation.resultMessage(reply.result());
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
        journal.confirmed(state);
        switch (request.operation()) {
            case STATUS -> {
                notice = "";
                if (state.owner() && (draft != null || journal.pendingMutation())) return loadList(Page.DEVICES, gateId);
                if (!state.owner()) clearDraft();
            }
            case PED -> {
                waitUntil = clock.getAsLong() + 5000;
                notice = "Request accepted";
            }
            case LIST -> {
                if (!state.complete()) return list(UUID.randomUUID(), gateId, state.revision, state.cursor());
                page = listDestination;
                updatingDevice = null;
                notice = "";
                if (journal.pendingMutation()) reconcile(journal);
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
