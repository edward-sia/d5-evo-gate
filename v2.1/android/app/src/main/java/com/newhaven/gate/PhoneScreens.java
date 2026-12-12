package com.newhaven.gate;

import static com.newhaven.gate.AccessProtocol.*;

import android.content.pm.PackageManager;
import android.graphics.Bitmap;
import android.view.Gravity;
import static com.newhaven.gate.R.color.*;
import static com.newhaven.gate.R.drawable.*;
import android.widget.*;
import java.util.function.Consumer;
import java.util.function.IntSupplier;
import java.util.function.IntConsumer;

final class PhoneScreens {
    private final NewhavenViews ui;
    private final GateSession session;
    private final AccessJournal journal;
    private final Consumer<Page> navigate;

    PhoneScreens(NewhavenViews ui, GateSession session, AccessJournal journal,
                 Consumer<Page> navigate) {
        this.ui = ui;
        this.session = session;
        this.journal = journal;
        this.navigate = navigate;
    }

    void home(Runnable connect, Runnable discard, Runnable openCode, IntSupplier countdown,
              Runnable move, IntConsumer scheduleTick) {
        AccessState state = session.state;
        if (session.draft != null) {
            ui.title("Review request");
            ui.requestId(session.draft.id());
            ui.primary("Check access", nh_refresh, connect);
            ui.link("Discard request", 0, discard);
        } else if (journal.knownRole() == DISABLED) {
            ui.title("Access disabled");
            ui.body("Ask your Admin to restore access.");
            ui.primary("Check access", nh_refresh, connect);
            if (session.notice.isEmpty()) ui.feedback(journal.lastConfirmed());
        } else if (journal.knownRole() == NONE || journal.knownRole() == AccessPresentation.UNKNOWN) {
            ui.join(session.notice.isEmpty() && journal.knownRole() == AccessPresentation.UNKNOWN, openCode, connect);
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
            if (session.notice.isEmpty()) ui.feedback(state.canPulse() ? "" : journal.lastConfirmed());
        }
    }

    void settings(Consumer<Page> loadList) {
        AccessState state = session.state;
        var context = ui.getContext();
        ui.title("Settings");
        if (state.owner()) ui.row(nh_phone, "Devices", "", "", () -> loadList.accept(Page.DEVICES));
        ui.row(nh_finger, "This phone", "", journal.roleLabel(), () -> navigate.accept(Page.PHONE));
        if (state.hasLegacyControl()) ui.row(nh_history, "Legacy access", "", state.grace ? "On" : "Off",
                () -> loadList.accept(Page.LEGACY));
        ui.space();
        try {
            ui.feedback("Newhaven " + context.getPackageManager().getPackageInfo(context.getPackageName(), 0).versionName);
        } catch (PackageManager.NameNotFoundException ignored) {
            ui.feedback("Newhaven");
        }
    }

    void phone(byte[] phoneId, Runnable connect, Runnable openCode) {
        ui.title("This phone");
        ui.body(journal.roleLabel());
        ui.requestId(phoneId);
        ui.row(nh_refresh, "Check access", "", "", connect);
        ui.row(ic_scan_qr, "Request code", "", "", openCode);
        ui.row(nh_advanced, "Advanced", "", "", () -> navigate.accept(Page.ADVANCED));
        if (!journal.lastConfirmed().isEmpty()) ui.body(journal.lastConfirmed());
    }

    void advanced(boolean canReplaceKey, Runnable replace) {
        ui.title("Advanced");
        if (AccessPresentation.showSetup(journal.knownRole()))
            ui.row(nh_key, "Admin setup & recovery", "", "", () -> navigate.accept(Page.SETUP));
        if (canReplaceKey)
            ui.row(nh_refresh, "Replace phone key", "", "", replace);
    }

    void setup(byte[] phoneId, Runnable export) {
        ui.title("Admin setup & recovery");
        ui.body("Export this phone’s public certificate for USB setup or Admin replacement.");
        ui.body("Phone fingerprint · SHA-256");
        ui.body(hex(phoneId)).setTextIsSelectable(true);
        ui.button("Export public certificate", nh_key, nh_soft, nh_link, export);
    }

    void code(Bitmap image, byte[] phoneId, Runnable share) {
        ImageView code = new ImageView(ui.getContext());
        code.setImageBitmap(Bitmap.createBitmap(image, 0, 0, image.getWidth(), image.getWidth()));
        code.setAdjustViewBounds(true);
        code.setMaxWidth(ui.dp(340));
        code.setContentDescription("Newhaven request QR code");
        ui.add(code, 16);
        LinearLayout.LayoutParams p = (LinearLayout.LayoutParams) code.getLayoutParams();
        p.width = -2;
        p.gravity = Gravity.CENTER_HORIZONTAL;
        ui.requestId(phoneId);
        ui.primary("Share request", nh_share, share);
    }
}
