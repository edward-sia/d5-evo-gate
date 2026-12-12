package com.newhaven.gate;

import static org.junit.Assert.*;
import static org.junit.Assume.assumeTrue;

import android.app.Instrumentation;
import android.content.Intent;
import android.os.SystemClock;
import android.view.ContextThemeWrapper;
import android.view.View;
import android.widget.CompoundButton;
import androidx.test.platform.app.InstrumentationRegistry;
import androidx.test.runner.AndroidJUnit4;
import java.util.concurrent.atomic.AtomicInteger;
import java.util.concurrent.atomic.AtomicReference;
import org.junit.Test;
import org.junit.runner.RunWith;

@RunWith(AndroidJUnit4.class)
public class OfflineNavigationTest {
    private final Instrumentation instrumentation = InstrumentationRegistry.getInstrumentation();

    private CompoundButton findSwitch(View v) {
        if (v instanceof CompoundButton button) return button;
        if (v instanceof android.view.ViewGroup group) {
            for (int i = 0; i < group.getChildCount(); i++) {
                CompoundButton child = findSwitch(group.getChildAt(i));
                if (child != null) return child;
            }
        }
        return null;
    }

    @Test public void switchWaitsForReadbackAndLocksWhilePending() {
        instrumentation.runOnMainSync(() -> {
            var context = new ContextThemeWrapper(instrumentation.getTargetContext(), R.style.Theme_D5EvoBleGate);
            var views = new NewhavenViews(context);
            AtomicInteger requests = new AtomicInteger();
            views.accessSwitch(true, "Enabled", requests::incrementAndGet);
            CompoundButton toggle = findSwitch(views);
            assertNotNull(toggle);
            assertTrue(toggle.isChecked());
            toggle.performClick();
            assertEquals(1, requests.get());
            assertTrue(toggle.isChecked());
            views.removeAllViews();
            views.accessSwitch(true, "Updating…", null);
            toggle = findSwitch(views);
            assertFalse(toggle.isEnabled());
            assertTrue(toggle.isChecked());
            views.removeAllViews();
            views.accessSwitch(false, "Disabled", requests::incrementAndGet);
            toggle = findSwitch(views);
            assertFalse(toggle.isChecked());
        });
    }

    @Test public void renderOfflineScreens() {
        assumeTrue("Optional screenshots", "true".equals(InstrumentationRegistry.getArguments().getString("screens")));
        instrumentation.runOnMainSync(() -> {
            for (boolean dark : new boolean[]{false, true}) {
                var base = instrumentation.getTargetContext();
                var config = new android.content.res.Configuration(base.getResources().getConfiguration());
                config.uiMode = (config.uiMode & ~48) | (dark ? 32 : 16);
                config.screenWidthDp = 393;
                var context = new ContextThemeWrapper(base.createConfigurationContext(config), R.style.Theme_D5EvoBleGate);
                for (String screen : new String[]{"join", "ready", "device"}) {
                    NewhavenViews v = new NewhavenViews(context);
                    Runnable noop = () -> {};
                    v.header(!screen.equals("device"), noop);
                    switch (screen) {
                        case "join" -> v.join(true, noop, noop);
                        case "ready" -> {
                            v.daily(0, noop);
                            v.feedback("");
                        }
                        case "device" -> {
                            v.back("Devices", noop);
                            byte[] id = new byte[32];
                            id[0] = 0x42;
                            v.deviceDetails(new AccessProtocol.Device(id, true, 1, "Alex’s iPhone", "2"), "Enabled", noop);
                            v.removeAction(noop);
                        }
                    }
                    int width = v.dp(393), height = v.dp(720);
                    v.measure(View.MeasureSpec.makeMeasureSpec(width, View.MeasureSpec.EXACTLY),
                            View.MeasureSpec.makeMeasureSpec(height, View.MeasureSpec.EXACTLY));
                    v.layout(0, 0, width, height);
                    var bitmap = android.graphics.Bitmap.createBitmap(width, height, android.graphics.Bitmap.Config.ARGB_8888);
                    var canvas = new android.graphics.Canvas(bitmap);
                    canvas.drawColor(context.getColor(R.color.nh_paper));
                    v.draw(canvas);
                    var file = new java.io.File(base.getCacheDir(), screen + (dark ? "-dark" : "") + ".png");
                    try (var out = new java.io.FileOutputStream(file)) {
                        assertTrue(bitmap.compress(android.graphics.Bitmap.CompressFormat.PNG, 100, out));
                    } catch (java.io.IOException e) { throw new AssertionError(e); }
                }
            }
        });
    }

    private void select(MainActivity activity, String name, boolean click) {
        long deadline = SystemClock.elapsedRealtime() + 10000;
        while (SystemClock.elapsedRealtime() < deadline) {
            AtomicReference<View> result = new AtomicReference<>();
            instrumentation.runOnMainSync(() -> {
                View root = activity.getWindow().getDecorView();
                View v = OwnerReconnectTest.find(root, name);
                if (v == null || !v.isEnabled()) return;
                if (click) {
                    while (!v.isClickable() && v.getParent() instanceof View parent) v = parent;
                    assertTrue(v.performClick());
                }
                result.set(v);
            });
            if (result.get() != null) return;
            SystemClock.sleep(40);
        }
        fail("Missing " + name);
    }

    @Test public void freshPhoneCanShowRequestAndFindSetupWithoutCheckingAccess() {
        assumeTrue("Requires a fresh test install with supported Keystore",
                "true".equals(InstrumentationRegistry.getArguments().getString("freshPhone")));
        Intent intent = new Intent(instrumentation.getTargetContext(), MainActivity.class)
                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TASK);
        MainActivity activity = (MainActivity) instrumentation.startActivitySync(intent);
        try {
            select(activity, "Check access", false);
            select(activity, "Request code", true);
            select(activity, "Share request", false);
            select(activity, "Back to gate", true);
            select(activity, "Settings", true);
            select(activity, "This phone", true);
            select(activity, "Advanced", true);
            select(activity, "Admin setup & recovery", true);
            select(activity, "Export public certificate", false);
        } finally {
            instrumentation.runOnMainSync(activity::finish);
        }
    }
}
