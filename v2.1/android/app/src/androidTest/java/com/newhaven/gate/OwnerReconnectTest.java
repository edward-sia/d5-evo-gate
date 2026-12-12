package com.newhaven.gate;

import static com.newhaven.gate.core.domain.Access.*;
import static com.newhaven.gate.core.presentation.OfflineNavigationTest.find;
import static org.junit.Assert.*;

import android.content.Context;
import android.graphics.Rect;
import android.os.SystemClock;
import android.view.View;
import android.view.inspector.WindowInspector;
import android.widget.Button;
import androidx.test.core.app.ActivityScenario;
import androidx.test.ext.junit.runners.AndroidJUnit4;
import androidx.test.filters.SdkSuppress;
import androidx.test.platform.app.InstrumentationRegistry;
import androidx.test.runner.lifecycle.ActivityLifecycleCallback;
import androidx.test.runner.lifecycle.ActivityLifecycleMonitorRegistry;
import androidx.test.runner.lifecycle.Stage;
import com.newhaven.gate.core.domain.GateAccess;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Collections;
import java.util.List;
import java.util.UUID;
import java.util.concurrent.atomic.AtomicBoolean;
import java.util.function.Consumer;
import org.junit.After;
import org.junit.Before;
import org.junit.Test;
import org.junit.runner.RunWith;

@RunWith(AndroidJUnit4.class)
public class OwnerReconnectTest {
    private static final String TENANT_ROW = "Alice, Unit 2B, Enabled";
    private final FakeGate gate = new FakeGate();
    private ActivityScenario<MainActivity> scenario;

    private static final class FakeGate implements GateAccess {
        final String scope = "test-" + UUID.randomUUID();
        final List<Integer> requests = new ArrayList<>();
        int role = OWNER;

        public boolean hasPermissions() { return true; }
        public void stop() {}

        public Phone load(boolean replace) {
            return new Phone(new byte[32], new byte[32], "D5V2.test", scope, this::prepare);
        }

        private Exchange prepare(Request request, Consumer<Outcome> finished) {
            int operation = request.operation();
            requests.add(operation);
            assertTrue("Unexpected write", operation == STATUS || operation == LIST);
            byte[] id = new byte[32];
            id[0] = 1;
            var device = new Device(id, true, 2, "Alice", "2B");
            Reply reply = new Reply(2, OK, role, false, role == OWNER, role == DISABLED ? 0 : 0x100000001L,
                    END, operation == LIST ? Collections.singletonList(device) : Collections.emptyList());
            return new Exchange() {
                public int operation() { return operation; }
                public void start() { finished.accept(new Outcome(reply, null, false)); }
                public void cancel() {}
            };
        }
    }

    @Before public void launch() {
        var monitor = ActivityLifecycleMonitorRegistry.getInstance();
        ActivityLifecycleCallback inject = (activity, stage) -> {
            if (stage == Stage.PRE_ON_CREATE && activity instanceof MainActivity main) main.access = gate;
        };
        monitor.addLifecycleCallback(inject);
        try {
            scenario = ActivityScenario.launch(MainActivity.class);
        } finally {
            monitor.removeLifecycleCallback(inject);
        }
        scenario.onActivity(activity -> assertSame(gate, activity.access));
        expect("Check access");
    }

    @After public void close() {
        if (scenario != null) scenario.close();
        InstrumentationRegistry.getInstrumentation().getTargetContext().deleteSharedPreferences(gate.scope);
    }

    private void expect(String label) {
        long deadline = SystemClock.elapsedRealtime() + 5000;
        var seen = new AtomicBoolean();
        while (SystemClock.elapsedRealtime() < deadline) {
            scenario.onActivity(activity -> seen.set(find(activity.getWindow().getDecorView(), label) != null));
            if (seen.get()) return;
            SystemClock.sleep(25);
        }
        fail("Missing " + label);
    }

    private void tap(String label) {
        expect(label);
        scenario.onActivity(activity -> {
            View target = find(activity.getWindow().getDecorView(), label);
            assertTrue(label, target.isClickable() && target.isEnabled() && target.performClick());
        });
    }

    private void back() {
        scenario.onActivity(activity -> activity.getOnBackPressedDispatcher().onBackPressed());
    }

    private void ownerSettings() {
        tap("Check access");
        expect("Pedestrian");
        tap("Settings");
        expect("Devices");
    }

    @Test public void refreshFetchesFiveFreshListsAndBothBackControlsReturnToTheRoster() {
        ownerSettings();
        tap("Devices");
        for (int i = 0; i < 5; i++) tap("Refresh");
        tap("Add device");
        expect("Import request image");
        scenario.onActivity(activity -> {
            View root = activity.getWindow().getDecorView();
            int gap = Math.round(8 * activity.getResources().getDisplayMetrics().density);
            Rect prior = null;
            for (String label : new String[]{"Scan QR code", "Import request image"}) {
                View button = find(root, label);
                assertTrue(label, button instanceof Button && button.isClickable() && button.isEnabled());
                Rect bounds = new Rect();
                assertTrue(label, button.getGlobalVisibleRect(bounds));
                assertTrue(label, bounds.height() >= Math.round(48 * activity.getResources().getDisplayMetrics().density));
                if (prior != null) {
                    assertEquals(prior.left, bounds.left);
                    assertEquals(prior.right, bounds.right);
                    assertTrue(bounds.top - prior.bottom >= gap);
                }
                prior = bounds;
            }
        });
        tap("Devices");
        tap("Add device");
        back();
        expect(TENANT_ROW);
        back();
        expect("Legacy access, Off");
        assertEquals(Arrays.asList(STATUS, LIST, LIST, LIST, LIST, LIST, LIST), gate.requests);
    }

    @SdkSuppress(minSdkVersion = 29)
    @Test public void cancellingDeleteAndLegacyLeavesRosterAndPreferencesUntouched() {
        ownerSettings();
        tap("Devices");
        tap(TENANT_ROW);
        expect("Pedestrian access");
        tap("Delete device");
        cancelDialog("Delete device?");
        tap("Devices");
        tap("Refresh");
        expect(TENANT_ROW);
        back();
        tap("Legacy access, Off");
        tap("Turn on");
        cancelDialog("Allow shared access?");
        expect("Turn on");
        tap("Settings");
        tap("Legacy access, Off");
        expect("Turn on");
        assertEquals(Arrays.asList(STATUS, LIST, LIST, LIST, LIST), gate.requests);
        var prefs = InstrumentationRegistry.getInstrumentation().getTargetContext()
                .getSharedPreferences(gate.scope, Context.MODE_PRIVATE);
        assertFalse(prefs.contains("pending"));
        assertFalse(prefs.getBoolean("legacy", true));
    }

    private void cancelDialog(String title) {
        scenario.onActivity(activity -> {
            for (View root : WindowInspector.getGlobalWindowViews()) {
                if (find(root, title) == null) continue;
                View cancel = find(root, "Cancel");
                assertNotNull(cancel);
                assertTrue(cancel.performClick());
                return;
            }
            fail("Missing dialog " + title);
        });
        InstrumentationRegistry.getInstrumentation().waitForIdleSync();
        scenario.onActivity(activity -> {
            for (View root : WindowInspector.getGlobalWindowViews()) assertNull(find(root, title));
        });
    }

    @Test public void requestCodeOpensFromHomeAndPhoneAndReturnsToItsOrigin() {
        tap("Request code");
        expect("Newhaven request QR code");
        expect("Share request");
        back();
        expect("Join Newhaven");
        tap("Settings");
        tap("This phone, Unchecked");
        tap("Request code");
        expect("Share request");
        back();
        expect("Advanced");
        assertTrue(gate.requests.isEmpty());
    }

    @Test public void newPhoneCanReachCertificateExport() {
        tap("Settings");
        tap("This phone, Unchecked");
        tap("Advanced");
        tap("Admin setup & recovery");
        expect("Export public certificate");
        assertTrue(gate.requests.isEmpty());
    }

    @Test public void disabledPhoneCannotMoveOrManageDevices() {
        gate.role = DISABLED;
        tap("Check access");
        expect("Access disabled");
        scenario.onActivity(activity -> assertNull(find(activity.getWindow().getDecorView(), "Pedestrian")));
        tap("Settings");
        expect("This phone, Disabled");
        scenario.onActivity(activity -> assertNull(find(activity.getWindow().getDecorView(), "Devices")));
        assertEquals(Collections.singletonList(STATUS), gate.requests);
    }
}
