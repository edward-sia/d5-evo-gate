package com.newhaven.gate;

import static com.newhaven.gate.AccessProtocol.*;
import static com.newhaven.gate.OfflineNavigationTest.buttonBounds;
import static com.newhaven.gate.OfflineNavigationTest.find;
import static com.newhaven.gate.OfflineNavigationTest.layoutScreen;
import static org.junit.Assert.*;

import android.content.Context;
import android.view.ContextThemeWrapper;
import android.widget.Button;
import androidx.test.ext.junit.runners.AndroidJUnit4;
import androidx.test.platform.app.InstrumentationRegistry;
import java.util.Collections;
import java.util.UUID;
import java.util.concurrent.atomic.AtomicInteger;
import org.junit.Test;
import org.junit.runner.RunWith;

@RunWith(AndroidJUnit4.class)
public class OwnerReconnectTest {
    @Test public void repeatedOwnerReadbackAndOfflineNavigation() {
        var instrumentation = InstrumentationRegistry.getInstrumentation();
        instrumentation.runOnMainSync(() -> {
            var base = instrumentation.getTargetContext();
            var context = new ContextThemeWrapper(base, R.style.Theme_D5EvoBleGate);
            String scope = "test-" + UUID.randomUUID();
            try {
                var journal = new AccessJournal(base.getSharedPreferences(scope, Context.MODE_PRIVATE));
                var session = new GateSession();
                var views = new NewhavenViews(context);
                var phone = new PhoneScreens(views, session, journal, p -> session.page = p);
                var cancelled = new java.util.ArrayList<String>();
                var owner = new OwnerScreens(views, session, journal, p -> session.page = p, () -> fail(),
                        (title, message, positive, action) -> cancelled.add(title));
                byte[] gate = new byte[32];
                byte[] tenant = new byte[32];
                tenant[0] = 1;
                var device = new Device(tenant, true, 2, "Alice", "2B");
                phone.advanced(true, () -> fail());
                assertNotNull(find(views, "Admin setup & recovery"));
                views.removeAllViews();
                phone.setup(tenant, () -> fail());
                assertNotNull(find(views, "Export public certificate"));
                session.state.accept(status(UUID.randomUUID(), gate),
                        new Reply(2, OK, DISABLED, 0, 0, END, Collections.emptyList()));
                journal.confirmed(session.state);
                views.removeAllViews();
                phone.home(() -> fail(), () -> fail(), () -> fail(), () -> 0, () -> fail(), wait -> fail());
                assertNotNull(find(views, "Access disabled"));
                assertNull(find(views, "Pedestrian"));
                assertNotNull(find(views, "Check access"));
                var refresh = new AtomicInteger();
                for (int i = 0; i < 5; i++) {
                    session.state.clear();
                    session.state.accept(status(UUID.randomUUID(), gate),
                            new Reply(2, OK, OWNER, 2, 0x100000001L, END, Collections.emptyList()));
                    journal.confirmed(session.state);
                    views.removeAllViews();
                    phone.settings(p -> session.page = p);
                    assertNotNull(find(views, "Legacy access, Off"));
                    assertTrue(find(views, "Devices").performClick());
                    assertEquals(Page.DEVICES, session.page);
                    session.state.accept(session.loadList(Page.DEVICES, gate),
                            new Reply(2, OK, OWNER, 2, 0x100000001L, END, Collections.singletonList(device)));
                    views.removeAllViews();
                    owner.devices(refresh::incrementAndGet);
                    assertTrue(find(views, "Refresh").performClick());
                }
                assertEquals(5, refresh.get());
                assertTrue(find(views, "Add device").performClick());
                assertEquals(Page.ADD, session.page);
                views.removeAllViews();
                owner.add(() -> fail(), () -> fail());
                layoutScreen(views);
                for (String label : new String[]{"Scan QR code", "Import request image"}) {
                    var button = find(views, label);
                    assertTrue(button instanceof Button);
                    assertTrue(button.isClickable() && button.isEnabled());
                }
                var scan = buttonBounds(views, "Scan QR code");
                var pick = buttonBounds(views, "Import request image");
                assertEquals(scan.left, pick.left);
                assertEquals(scan.right, pick.right);
                assertTrue(pick.top - scan.bottom >= views.dp(8));
                views.removeAllViews();
                owner.legacy(() -> gate, request -> fail());
                session.page = Page.LEGACY;
                assertTrue(find(views, "Turn on").performClick());
                assertFalse(session.state.grace);
                session.page = Page.DEVICE;
                session.selected = hex(tenant);
                views.removeAllViews();
                owner.device(() -> false, () -> gate, request -> fail());
                assertTrue(find(views, "Delete device").performClick());
                assertNotNull(session.state.find(hex(tenant)));
                assertEquals(java.util.Arrays.asList("Allow shared access?", "Delete device?"), cancelled);
                assertNotNull(find(views, "Pedestrian access"));
                assertEquals(0, journal.pending());
            } finally {
                base.deleteSharedPreferences(scope);
            }
        });
    }
}
