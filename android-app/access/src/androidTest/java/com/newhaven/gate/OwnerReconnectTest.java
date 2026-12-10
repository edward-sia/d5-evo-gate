package com.newhaven.gate;

import static org.junit.Assert.*;
import static org.junit.Assume.assumeTrue;

import android.app.Instrumentation;
import android.content.Intent;
import android.os.SystemClock;
import android.view.View;
import android.view.ViewGroup;
import android.widget.TextView;
import androidx.test.platform.app.InstrumentationRegistry;
import androidx.test.runner.AndroidJUnit4;
import java.util.concurrent.atomic.AtomicBoolean;
import java.util.concurrent.atomic.AtomicReference;
import org.junit.Test;
import org.junit.runner.RunWith;

// Opt in only on an enrolled bench owner. Exercise the actual UI and radio.
// This test only reads status and the roster. Never select a movement or mutation.
@RunWith(AndroidJUnit4.class)
public class OwnerReconnectTest {
    private final Instrumentation instrumentation = InstrumentationRegistry.getInstrumentation();

    static View find(View view, String label) {
        if (view.getVisibility() != View.VISIBLE) return null;
        if (label.equals(view.getContentDescription())) return view;
        if (view instanceof TextView text && label.contentEquals(text.getText())) return text;
        if (view instanceof ViewGroup group) {
            for (int i = 0; i < group.getChildCount(); i++) {
                View match = find(group.getChildAt(i), label);
                if (match != null) return match;
            }
        }
        return null;
    }

    private void select(MainActivity activity, String label, boolean click) {
        long deadline = SystemClock.elapsedRealtime() + 25000;
        AtomicBoolean done = new AtomicBoolean();
        AtomicReference<String> failure = new AtomicReference<>();
        while (SystemClock.elapsedRealtime() < deadline) {
            instrumentation.runOnMainSync(() -> {
                View root = activity.getWindow().getDecorView();
                if (find(root, "Write rejected.") != null) failure.set("Write rejected during owner navigation");
                View match = find(root, label);
                while (match != null && !match.isClickable() && match.getParent() instanceof View parent) match = parent;
                if (match != null && match.isClickable() && match.isEnabled()) {
                    done.set(!click || match.performClick());
                }
            });
            if (failure.get() != null) fail(failure.get());
            if (done.get()) return;
            SystemClock.sleep(40);
        }
        fail("Timed out waiting for " + (label.endsWith(", Enabled") || label.endsWith(", Disabled") ? "device row" : label));
    }

    @Test public void immediateOwnerListAndRepeatedRefresh() {
        assumeTrue("Requires a connected isolated controller and enrolled owner",
                "true".equals(InstrumentationRegistry.getArguments().getString("isolatedOwner")));
        Intent intent = new Intent(instrumentation.getTargetContext(), MainActivity.class)
                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TASK);
        MainActivity activity = (MainActivity) instrumentation.startActivitySync(intent);
        try {
            select(activity, "Check access", true);
            select(activity, "Settings", true);
            select(activity, "Devices", true);
            for (int i = 0; i < 5; i++) select(activity, "Refresh", true);
            select(activity, "Add device", false);
        } finally {
            instrumentation.runOnMainSync(activity::finish);
        }
    }

    // Check the real chooser without starting the camera, opening files or granting access.
    @Test public void addDeviceOffersTwoButtonsAndBack() {
        assumeTrue("Requires an enrolled owner on the isolated controller",
                "true".equals(InstrumentationRegistry.getArguments().getString("isolatedOwner")));
        Intent intent = new Intent(instrumentation.getTargetContext(), MainActivity.class)
                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TASK);
        MainActivity activity = (MainActivity) instrumentation.startActivitySync(intent);
        try {
            select(activity, "Check access", true);
            select(activity, "Settings", true);
            select(activity, "Devices", true);
            select(activity, "Add device", true);
            instrumentation.getUiAutomation().waitForIdle(300, 5000);
            var dialog = instrumentation.getUiAutomation().getRootInActiveWindow();
            assertNotNull(dialog);
            float density = activity.getResources().getDisplayMetrics().density;
            android.graphics.Rect previous = null;
            for (String label : new String[]{"Scan QR code", "Import request image"}) {
                var matches = dialog.findAccessibilityNodeInfosByText(label);
                assertEquals(label, 1, matches.size());
                var button = matches.get(0);
                assertEquals("android.widget.Button", button.getClassName().toString());
                assertTrue(button.isEnabled() && button.isClickable());
                var bounds = new android.graphics.Rect();
                button.getBoundsInScreen(bounds);
                assertTrue(label, bounds.height() >= Math.round(48 * density));
                if (previous != null) {
                    assertEquals(previous.left, bounds.left);
                    assertEquals(previous.right, bounds.right);
                    assertTrue(bounds.top - previous.bottom >= Math.round(8 * density));
                }
                previous = bounds;
            }
            select(activity, "Devices", true);
            select(activity, "Refresh", false);
        } catch (java.util.concurrent.TimeoutException e) {
            throw new AssertionError("Chooser did not settle", e);
        } finally {
            instrumentation.runOnMainSync(activity::finish);
        }
    }

    private static String firstDevice(View view) {
        String description = String.valueOf(view.getContentDescription());
        if (description.endsWith(", Enabled") || description.endsWith(", Disabled")) return description;
        if (view instanceof ViewGroup group) {
            for (int i = 0; i < group.getChildCount(); i++) {
                String found = firstDevice(group.getChildAt(i));
                if (found != null) return found;
            }
        }
        return null;
    }

    private void cancelDialog(String title) {
        long deadline = SystemClock.elapsedRealtime() + 5000;
        while (SystemClock.elapsedRealtime() < deadline) {
            var dialog = instrumentation.getUiAutomation().getRootInActiveWindow();
            if (dialog != null && instrumentation.getTargetContext().getPackageName().contentEquals(dialog.getPackageName())
                    && !dialog.findAccessibilityNodeInfosByText(title).isEmpty()) {
                for (var action : dialog.findAccessibilityNodeInfosByText("Cancel")) {
                    if (action.getText() != null && "Cancel".equalsIgnoreCase(action.getText().toString())
                            && action.performAction(android.view.accessibility.AccessibilityNodeInfo.ACTION_CLICK))
                        return;
                }
            }
            SystemClock.sleep(80);
        }
        fail("Missing confirmation or Cancel");
    }

    // Requires at least one disposable tenant. Never approve the deletion.
    @Test public void inspectDeviceAndCancelDeletion() {
        assumeTrue("Requires a populated isolated roster",
                "true".equals(InstrumentationRegistry.getArguments().getString("isolatedRoster")));
        Intent intent = new Intent(instrumentation.getTargetContext(), MainActivity.class)
                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TASK);
        MainActivity activity = (MainActivity) instrumentation.startActivitySync(intent);
        try {
            select(activity, "Check access", true);
            select(activity, "Settings", true);
            select(activity, "Devices", true);
            select(activity, "Add device", false);
            AtomicReference<String> row = new AtomicReference<>();
            instrumentation.runOnMainSync(() -> row.set(firstDevice(activity.getWindow().getDecorView())));
            assertNotNull("Expected an enrolled test phone", row.get());
            select(activity, row.get(), true);
            select(activity, "Pedestrian access", false);
            select(activity, "Delete device", true);
            cancelDialog("Delete device?");
            select(activity, "Devices", true);
            select(activity, "Refresh", true);
            select(activity, row.get(), false);
        } finally {
            instrumentation.runOnMainSync(activity::finish);
        }
    }

    // Opt in with legacy configured and OFF. Never press Enable.
    @Test public void cancelLegacyEnableKeepsSwitchOff() {
        assumeTrue("Requires a configured isolated owner with legacy access off",
                "true".equals(InstrumentationRegistry.getArguments().getString("isolatedLegacyOff")));
        Intent intent = new Intent(instrumentation.getTargetContext(), MainActivity.class)
                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TASK);
        MainActivity activity = (MainActivity) instrumentation.startActivitySync(intent);
        try {
            select(activity, "Check access", true);
            select(activity, "Settings", true);
            select(activity, "Legacy access", true);
            select(activity, "Turn on", true);
            cancelDialog("Allow shared access?");
            select(activity, "Turn on", false);
            select(activity, "Settings", true);
            select(activity, "Legacy access", true);
            select(activity, "Turn on", false);
        } finally {
            instrumentation.runOnMainSync(activity::finish);
        }
    }
}
