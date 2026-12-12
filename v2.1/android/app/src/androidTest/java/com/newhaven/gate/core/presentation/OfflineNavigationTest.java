package com.newhaven.gate.core.presentation;

import static org.junit.Assert.*;

import android.app.Instrumentation;
import android.graphics.Rect;
import android.view.ContextThemeWrapper;
import android.view.View;
import android.view.ViewGroup;
import android.widget.CompoundButton;
import android.widget.TextView;
import androidx.test.ext.junit.runners.AndroidJUnit4;
import androidx.test.platform.app.InstrumentationRegistry;
import com.newhaven.gate.R;
import java.util.concurrent.atomic.AtomicInteger;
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

    public static View find(View view, String label) {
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

    static void layoutScreen(NewhavenViews views) {
        views.measure(View.MeasureSpec.makeMeasureSpec(views.dp(393), View.MeasureSpec.EXACTLY),
                View.MeasureSpec.makeMeasureSpec(0, View.MeasureSpec.UNSPECIFIED));
        views.layout(0, 0, views.getMeasuredWidth(), views.getMeasuredHeight());
    }

    static Rect buttonBounds(NewhavenViews views, String label) {
        View button = find(views, label);
        assertNotNull(label, button);
        Rect bounds = new Rect();
        button.getDrawingRect(bounds);
        views.offsetDescendantRectToMyCoords(button, bounds);
        assertTrue(label, bounds.width() > 0 && bounds.height() >= views.dp(48));
        assertTrue(label, bounds.left >= 0 && bounds.right <= views.getWidth());
        assertTrue(label, bounds.top >= 0 && bounds.bottom <= views.getHeight());
        return bounds;
    }

    @Test public void screensRespectThemeAndLargeType() {
        instrumentation.runOnMainSync(() -> {
            for (boolean dark : new boolean[]{false, true}) {
                for (float scale : new float[]{1f, 1.8f}) {
                    var base = instrumentation.getTargetContext();
                    var config = new android.content.res.Configuration(base.getResources().getConfiguration());
                    config.uiMode = (config.uiMode & ~48) | (dark ? 32 : 16);
                    config.screenWidthDp = 393;
                    config.fontScale = scale;
                    var context = new ContextThemeWrapper(base.createConfigurationContext(config), R.style.Theme_D5EvoBleGate);
                    var views = new NewhavenViews(context);
                    Runnable noop = () -> {};
                    views.join(true, noop, noop);
                    layoutScreen(views);
                    Rect request = buttonBounds(views, "Request code");
                    Rect check = buttonBounds(views, "Check access");
                    assertTrue(request.bottom <= check.top);
                    views.removeAllViews();
                    views.daily(0, noop);
                    layoutScreen(views);
                    buttonBounds(views, "Pedestrian");
                    assertNotNull(find(views, "Ready"));
                    assertTrue(find(views, "Pedestrian").isEnabled());
                    views.removeAllViews();
                    views.daily(3, noop);
                    layoutScreen(views);
                    buttonBounds(views, "Wait 3s");
                    assertFalse(find(views, "Wait 3s").isEnabled());
                }
            }
        });
    }
}
