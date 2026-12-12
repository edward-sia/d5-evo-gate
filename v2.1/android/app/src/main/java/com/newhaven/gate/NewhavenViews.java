package com.newhaven.gate;

import android.content.Context;
import android.widget.*;
import com.google.android.material.button.MaterialButton;

import static com.newhaven.gate.R.color.*;
import static com.newhaven.gate.R.drawable.*;

final class NewhavenViews extends NewhavenControls {
    NewhavenViews(Context context) { super(context); }

    void join(boolean unchecked, Runnable code, Runnable check) {
        illustration(true);
        title("Join Newhaven");
        body("Show or send your code to the Admin.");
        primary("Request code", ic_scan_qr, code);
        link("Check access", nh_refresh, check);
        if (unchecked) feedback("Access not checked");
    }

    void pedestrian(String title, boolean enabled, Runnable action) {
        MaterialButton b = primary(title, nh_walk, action);
        b.setTextSize(20);
        b.setMinHeight(dp(76));
        b.setEnabled(enabled);
        b.setAlpha(enabled ? 1 : .6f);
    }

    void daily(int wait, Runnable move) {
        illustration(false);
        space();
        if (wait == 0) ready();
        pedestrian(wait == 0 ? "Pedestrian" : "Wait " + wait + "s", wait == 0, move);
    }

    void deviceDetails(AccessProtocol.Device device, String status, Runnable change) {
        title(device.label());
        if (!device.unit().isEmpty()) body("Unit " + device.unit());
        accessSwitch(device.enabled(), status, change);
        requestId(device.id());
    }

    void removeAction(Runnable remove) {
        space();
        button("Delete device", nh_trash, 0, nh_bad, remove);
    }
}
