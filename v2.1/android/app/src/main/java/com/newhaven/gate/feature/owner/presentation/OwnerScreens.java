package com.newhaven.gate.feature.owner.presentation;

import static com.newhaven.gate.R.color.*;
import static com.newhaven.gate.R.drawable.*;
import static com.newhaven.gate.core.domain.Access.*;

import android.view.LayoutInflater;
import android.view.View;
import com.newhaven.gate.R;
import com.newhaven.gate.core.domain.AccessState;
import com.newhaven.gate.core.domain.Journal;
import com.newhaven.gate.core.presentation.GateSession;
import com.newhaven.gate.core.presentation.NewhavenViews;
import com.newhaven.gate.navigation.Page;
import java.util.UUID;
import java.util.function.BooleanSupplier;
import java.util.function.Consumer;
import java.util.function.Supplier;

public final class OwnerScreens {
    public static final String GRACE = "Legacy is on. Older apps can still use the shared phrase after individual access is removed.";

    private final NewhavenViews ui;
    private final GateSession session;
    private final AccessState state;
    private final Journal journal;
    private final Consumer<Page> go;
    private final Runnable connect;
    private final Confirmation confirmation;

    public interface Confirmation {
        void show(String title, String message, String positive, Runnable action);
    }

    public OwnerScreens(NewhavenViews ui, GateSession session, Journal journal, Consumer<Page> go, Runnable connect,
                        Confirmation confirmation) {
        this.ui = ui;
        this.session = session;
        this.state = session.state();
        this.journal = journal;
        this.go = go;
        this.connect = connect;
        this.confirmation = confirmation;
    }

    public void legacy(Supplier<byte[]> gate, Consumer<Request> send) {
        ui.title("Legacy access");
        if (!state.canShowLegacy()) { ui.body("Legacy control unavailable"); return; }
        long revision = state.revision();
        boolean current = state.grace();
        ui.body("Shared access for older apps · " + (current ? "On" : "Off"));
        if (journal.pending() != 0) return;
        ui.button(current ? "Turn off" : "Turn on", nh_history, nh_soft, nh_link, () -> {
            Runnable change = () -> {
                if (session.page() == Page.LEGACY && state.canShowLegacy() && state.revision() == revision &&
                        state.grace() == current && journal.pending() == 0)
                    send.accept(setLegacy(UUID.randomUUID(), gate.get(), revision, !current));
            };
            if (current) change.run();
            else confirmation.show("Allow shared access?",
                    "Older apps can still use the shared phrase after you disable or delete a phone.",
                    "Turn on Legacy access", change);
        });
    }

    public void devices(Runnable refresh) {
        ui.title("Devices");
        if (!state.complete()) { ui.primary("Check access", nh_refresh, connect); return; }
        ui.body(state.count() + " of " + MAX_TENANTS + " tenants");
        if (journal.pending() == 0) ui.primary(ui.getContext().getString(R.string.add_device_title), nh_plus, () -> go.accept(Page.ADD));
        for (Device device : state.roster()) {
            ui.row(nh_phone, device.label(), device.unit().isEmpty() ? "" : "Unit " + device.unit(),
                    device.enabled() ? "Enabled" : "Disabled", () -> {
                        session.select(device);
                        go.accept(Page.DEVICE);
                    });
        }
        if (state.count() == 0) ui.body("No tenant phones are enrolled.");
        ui.link("Refresh", nh_refresh, refresh);
    }

    public void device(BooleanSupplier busy, Supplier<byte[]> gate, Consumer<Request> send) {
        Device device = state.find(session.selected());
        if (device == null) {
            if (session.updatingDevice() != null && changesAccess(journal.pending()))
                ui.deviceDetails(session.updatingDevice(), "Last confirmed · " + (session.updatingDevice().enabled() ? "Enabled" : "Disabled"), null);
            else ui.primary("Check access", nh_refresh, connect);
            return;
        }
        ui.deviceDetails(device, device.enabled() ? "Enabled" : "Disabled", journal.pending() != 0 ? null : () -> {
            if (state.find(session.selected()) != device || busy.getAsBoolean() || journal.pending() != 0) return;
            session.updating(device);
            send.accept(setEnabled(UUID.randomUUID(), gate.get(), state.revision(), device.id(), !device.enabled()));
        });
        if (journal.pending() == 0) {
            ui.removeAction(() -> confirmDelete(device, gate, send));
        }
    }

    public void add(Runnable scan, Runnable pick) {
        ui.title(ui.getContext().getString(R.string.add_device_title));
        View choices = LayoutInflater.from(ui.getContext()).inflate(R.layout.dialog_add_device, ui, false);
        ui.add(choices, 16);
        choices.findViewById(R.id.scan_request).setOnClickListener(v -> scan.run());
        choices.findViewById(R.id.import_request).setOnClickListener(v -> pick.run());
    }

    private String describe(Device device) {
        return device.label() + (device.unit().isEmpty() ? "" : " · Unit " + device.unit()) +
                "\nRequest ID " + requestID(device.id());
    }

    private void confirmDelete(Device device, Supplier<byte[]> gate, Consumer<Request> send) {
        String legacy = state.grace() ? "\n\n" + GRACE : "";
        confirmation.show("Delete device?",
                describe(device) + "\n\nAccess ends · New approval required" + legacy, "Delete", () -> {
                    if (state.find(session.selected()) == device)
                        send.accept(delete(UUID.randomUUID(), gate.get(), state.revision(), device.id()));
                });
    }
}
