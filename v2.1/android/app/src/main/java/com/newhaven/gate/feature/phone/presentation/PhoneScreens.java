package com.newhaven.gate.feature.phone.presentation;

import static com.newhaven.gate.R.color.*;
import static com.newhaven.gate.R.drawable.*;
import static com.newhaven.gate.core.domain.Access.*;

import android.content.pm.PackageManager;
import com.newhaven.gate.core.domain.AccessState;
import com.newhaven.gate.core.domain.Journal;
import com.newhaven.gate.core.presentation.AccessPresentation;
import com.newhaven.gate.core.presentation.GateSession;
import com.newhaven.gate.core.presentation.NewhavenViews;
import com.newhaven.gate.navigation.Page;
import java.util.function.Consumer;
import java.util.function.IntConsumer;
import java.util.function.IntSupplier;

public final class PhoneScreens {
    private final NewhavenViews ui;
    private final GateSession session;
    private final Journal journal;
    private final Consumer<Page> navigate;

    public PhoneScreens(NewhavenViews ui, GateSession session, Journal journal,
                        Consumer<Page> navigate) {
        this.ui = ui;
        this.session = session;
        this.journal = journal;
        this.navigate = navigate;
    }

    public void home(Runnable connect, Runnable discard, Runnable openCode, IntSupplier countdown,
                     Runnable move, IntConsumer scheduleTick) {
        AccessState state = session.state();
        if (session.draft() != null) {
            ui.title("Review request");
            ui.requestId(session.draft().id());
            ui.primary("Check access", nh_refresh, connect);
            ui.link("Discard request", 0, discard);
            return;
        }
        int role = AccessPresentation.knownRole(journal);
        if (role == DISABLED) {
            ui.title("Access disabled");
            ui.body("Ask your Admin to restore access.");
            ui.primary("Check access", nh_refresh, connect);
            if (session.notice().isEmpty()) ui.feedback(AccessPresentation.lastConfirmed(journal));
        } else if (role == NONE || role == AccessPresentation.UNKNOWN) {
            ui.join(session.notice().isEmpty() && role == AccessPresentation.UNKNOWN, openCode, connect);
        } else {
            if (journal.pending() != 0) return;
            if (!state.canPulse()) {
                ui.illustration(false);
                ui.space();
                ui.primary("Check access", nh_refresh, connect);
            } else {
                int wait = countdown.getAsInt();
                ui.daily(wait, move);
                if (wait > 0) scheduleTick.accept(wait);
            }
            if (session.notice().isEmpty()) ui.feedback(state.canPulse() ? "" : AccessPresentation.lastConfirmed(journal));
        }
    }

    public void settings(Consumer<Page> loadList) {
        AccessState state = session.state();
        var context = ui.getContext();
        ui.title("Settings");
        if (state.owner()) ui.row(nh_phone, "Devices", "", "", () -> loadList.accept(Page.DEVICES));
        ui.row(nh_finger, "This phone", "", AccessPresentation.roleLabel(journal), () -> navigate.accept(Page.PHONE));
        if (state.hasLegacyControl()) ui.row(nh_history, "Legacy access", "", state.grace() ? "On" : "Off",
                () -> loadList.accept(Page.LEGACY));
        ui.space();
        try {
            ui.feedback("Newhaven " + context.getPackageManager().getPackageInfo(context.getPackageName(), 0).versionName);
        } catch (PackageManager.NameNotFoundException ignored) {
            ui.feedback("Newhaven");
        }
    }

    public void phone(byte[] phoneId, Runnable connect, Runnable openCode) {
        ui.title("This phone");
        ui.body(AccessPresentation.roleLabel(journal));
        ui.requestId(phoneId);
        ui.row(nh_refresh, "Check access", "", "", connect);
        ui.row(ic_scan_qr, "Request code", "", "", openCode);
        ui.row(nh_advanced, "Advanced", "", "", () -> navigate.accept(Page.ADVANCED));
        String confirmed = AccessPresentation.lastConfirmed(journal);
        if (!confirmed.isEmpty()) ui.body(confirmed);
    }

    public void advanced(boolean canReplaceKey, Runnable replace) {
        ui.title("Advanced");
        if (AccessPresentation.showSetup(AccessPresentation.knownRole(journal)))
            ui.row(nh_key, "Admin setup & recovery", "", "", () -> navigate.accept(Page.SETUP));
        if (canReplaceKey)
            ui.row(nh_refresh, "Replace phone key", "", "", replace);
    }

    public void setup(byte[] phoneId, Runnable export) {
        ui.title("Admin setup & recovery");
        ui.body("Export this phone’s public certificate for USB setup or Admin replacement.");
        ui.body("Phone fingerprint · SHA-256");
        ui.body(hex(phoneId)).setTextIsSelectable(true);
        ui.button("Export public certificate", nh_key, nh_soft, nh_link, export);
    }
}
