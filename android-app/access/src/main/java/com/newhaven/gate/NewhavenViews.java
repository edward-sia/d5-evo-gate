package com.newhaven.gate;

import android.content.Context;
import android.content.res.ColorStateList;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.view.Gravity;
import android.view.View;
import android.widget.*;
import androidx.core.view.ViewCompat;
import com.google.android.material.button.MaterialButton;
import com.google.android.material.materialswitch.MaterialSwitch;

import static com.newhaven.gate.R.color.*;
import static com.newhaven.gate.R.drawable.*;

// Shared visual elements for the v2 screens. Each screen scrolls at large font sizes.
final class NewhavenViews extends LinearLayout {
    private final Context context;

    NewhavenViews(Context context) {
        super(context);
        this.context = context;
        setOrientation(VERTICAL);
        int side = dp(getResources().getConfiguration().screenWidthDp <= 380 ? 16 : 21);
        setPadding(side, dp(20), side, dp(23));
    }

    int dp(int n) { return Math.round(n * getResources().getDisplayMetrics().density); }
    int color(int id) { return context.getColor(id); }

    <T extends View> T add(T child, int gap) {
        LayoutParams p = new LayoutParams(-1, -2);
        p.topMargin = dp(gap);
        addView(child, p);
        return child;
    }

    void space() { addView(new Space(context), new LayoutParams(-1, dp(16), 1)); }

    void divider(int gap) {
        View line = add(new View(context), gap);
        line.setBackgroundColor(color(nh_line));
        line.getLayoutParams().height = Math.max(1, dp(1) / 2);
    }

    private GradientDrawable rounded(int fill, int radius) {
        GradientDrawable shape = new GradientDrawable();
        shape.setColor(fill);
        shape.setCornerRadius(dp(radius));
        return shape;
    }

    private TextView label(String s, int size, int tint, boolean bold) {
        TextView v = new TextView(context);
        v.setText(s);
        v.setTextSize(size);
        v.setTextColor(color(tint));
        if (bold) v.setTypeface(Typeface.DEFAULT_BOLD);
        return v;
    }

    TextView body(String s) { return add(label(s, 14, nh_sub, false), 6); }

    void title(String s) {
        TextView v = add(label(s, 28, nh_ink, true), 14);
        v.setLetterSpacing(-0.025f);
        ViewCompat.setAccessibilityHeading(v, true);
    }

    void warning(String s) {
        TextView v = add(label(s, 14, nh_warning_text, false), 14);
        v.setBackground(rounded(color(nh_warning), 12));
        v.setPadding(dp(13), dp(13), dp(13), dp(13));
        v.setAccessibilityLiveRegion(ACCESSIBILITY_LIVE_REGION_POLITE);
    }

    void feedback(String s) {
        TextView v = add(label(s, 14, nh_sub, false), 14);
        v.setGravity(Gravity.CENTER);
        v.setAccessibilityLiveRegion(ACCESSIBILITY_LIVE_REGION_POLITE);
    }

    void requestId(byte[] id) {
        add(label("Request ID", 14, nh_sub, false), 20);
        TextView v = add(label(AccessProtocol.requestID(id), 17, nh_ink, true), 6);
        v.setTypeface(Typeface.MONOSPACE, Typeface.BOLD);
        v.setLetterSpacing(0.06f);
        v.setTextIsSelectable(true);
    }

    private ImageView picture(int resource, int radius) {
        ImageView v = new androidx.appcompat.widget.AppCompatImageView(context) {
            private final android.graphics.Path clip = new android.graphics.Path();

            @Override protected void onSizeChanged(int w, int h, int oldW, int oldH) {
                super.onSizeChanged(w, h, oldW, oldH);
                clip.reset();
                clip.addRoundRect(0, 0, w, h, dp(radius), dp(radius), android.graphics.Path.Direction.CW);
            }

            @Override protected void onDraw(android.graphics.Canvas canvas) {
                int save = canvas.save();
                canvas.clipPath(clip);
                super.onDraw(canvas);
                canvas.restoreToCount(save);
            }
        };
        v.setImageResource(resource);
        v.setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_NO);
        return v;
    }

    void illustration(boolean join) {
        ImageView v = picture(newhaven_gate, 16);
        v.setAdjustViewBounds(true);
        v.setScaleType(ImageView.ScaleType.CENTER_CROP);
        add(v, 20);
        // Match the shorter crop on Join, and cap the height on wide screens.
        int width = dp(getResources().getConfiguration().screenWidthDp) - getPaddingLeft() - getPaddingRight();
        v.getLayoutParams().height = Math.min(dp(330), Math.round(width * (join ? .52f : .605f)));
    }

    private LinearLayout strip(int gap) {
        LinearLayout bar = add(new LinearLayout(context), gap);
        bar.setGravity(Gravity.CENTER_VERTICAL);
        return bar;
    }

    private ImageView icon(int id, int tint) {
        ImageView v = new ImageView(context);
        v.setImageResource(id);
        v.setColorFilter(color(tint));
        return v;
    }

    void header(boolean home, Runnable action) {
        LinearLayout bar = strip(0);
        bar.addView(picture(newhaven_mark, 9), dp(32), dp(32));
        TextView title = label("Newhaven", 21, nh_ink, true);
        title.setLetterSpacing(-0.03f);
        title.setPadding(dp(10), 0, 0, 0);
        bar.addView(title, new LayoutParams(0, -2, 1));
        ImageButton nav = new ImageButton(context);
        nav.setImageResource(home ? nh_settings : nh_home);
        nav.setColorFilter(color(nh_ink));
        nav.setBackground(rounded(color(nh_soft), 24));
        nav.setContentDescription(home ? "Settings" : "Back to gate");
        nav.setOnClickListener(v -> action.run());
        nav.setEnabled(action != null);
        bar.addView(nav, dp(48), dp(48));
    }

    void ready() {
        LinearLayout bar = strip(16);
        bar.setGravity(Gravity.CENTER);
        bar.addView(icon(nh_bluetooth, nh_good), dp(17), dp(17));
        TextView v = label("Ready", 16, nh_good, true);
        v.setPadding(dp(7), 0, 0, 0);
        bar.addView(v);
    }

    MaterialButton button(String title, int icon, int fill, int tint, Runnable action) {
        MaterialButton b = new MaterialButton(context, null, com.google.android.material.R.attr.materialButtonOutlinedStyle);
        b.setAllCaps(false);
        b.setStrokeWidth(0);
        b.setSingleLine(false);
        b.setText(title);
        b.setTextSize(16);
        b.setLetterSpacing(0);
        b.setTypeface(Typeface.DEFAULT_BOLD);
        b.setInsetTop(0);
        b.setInsetBottom(0);
        b.setMinHeight(dp(fill == 0 ? 48 : 54));
        b.setCornerRadius(dp(16));
        b.setBackgroundTintList(ColorStateList.valueOf(fill == 0 ? Color.TRANSPARENT : color(fill)));
        b.setTextColor(color(tint));
        if (icon != 0) {
            b.setIconResource(icon);
            b.setIconTint(ColorStateList.valueOf(color(tint)));
            b.setIconSize(dp(19));
            b.setIconGravity(MaterialButton.ICON_GRAVITY_TEXT_START);
        }
        b.setOnClickListener(v -> action.run());
        return add(b, 15);
    }

    MaterialButton primary(String title, int icon, Runnable action) {
        return button(title, icon, nh_action, nh_on_action, action);
    }

    MaterialButton link(String title, int icon, Runnable action) {
        return button(title, icon, 0, nh_link, action);
    }

    void back(String title, Runnable action) {
        MaterialButton b = link(title, nh_back, action);
        b.setGravity(Gravity.START | Gravity.CENTER_VERTICAL);
        b.setIconGravity(MaterialButton.ICON_GRAVITY_START);
        b.setPaddingRelative(0, 0, dp(12), 0);
        b.getLayoutParams().width = -2;
    }

    void row(int icon, String title, String detail, String value, Runnable action) {
        LinearLayout bar = strip(0);
        bar.setMinimumHeight(dp(56));
        bar.setPadding(0, dp(15), 0, dp(15));
        bar.addView(icon(icon, nh_ink), dp(21), dp(21));
        LinearLayout names = new LinearLayout(context);
        names.setOrientation(VERTICAL);
        names.setPadding(dp(12), 0, dp(8), 0);
        names.addView(label(title, 16, nh_ink, true));
        if (!detail.isEmpty()) names.addView(label(detail, 14, nh_sub, false));
        bar.addView(names, new LayoutParams(0, -2, 1));
        if (!value.isEmpty()) {
            TextView status = label(value, 14, value.equals("Enabled") ? nh_good : nh_sub, false);
            status.setPadding(0, 0, dp(8), 0);
            bar.addView(status);
        }
        bar.addView(icon(nh_next, nh_sub), dp(18), dp(18));
        String description = title + (detail.isEmpty() ? "" : ", " + detail) + (value.isEmpty() ? "" : ", " + value);
        bar.setContentDescription(description);
        for (int i = 0; i < bar.getChildCount(); i++)
            bar.getChildAt(i).setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_NO_HIDE_DESCENDANTS);
        bar.setOnClickListener(v -> action.run());
        bar.setFocusable(true);
        divider(0);
    }

    void accessSwitch(boolean enabled, String status, Runnable change) {
        divider(20);
        LinearLayout bar = strip(0);
        bar.setPadding(0, dp(12), 0, dp(12));
        LinearLayout labels = new LinearLayout(context);
        labels.setOrientation(VERTICAL);
        labels.addView(label("Pedestrian access", 16, nh_ink, true));
        labels.addView(label(status, 14, nh_sub, false));
        labels.setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_NO_HIDE_DESCENDANTS);
        bar.addView(labels, new LayoutParams(0, -2, 1));
        MaterialSwitch toggle = new MaterialSwitch(context);
        toggle.setContentDescription("Pedestrian access");
        ViewCompat.setStateDescription(toggle, status);
        toggle.setSaveEnabled(false);
        toggle.setMinHeight(dp(48));
        toggle.setChecked(enabled);
        toggle.setTrackTintList(ColorStateList.valueOf(enabled ? 0xff147650 : 0xff6e7884));
        toggle.setThumbTintList(ColorStateList.valueOf(Color.WHITE));
        toggle.setThumbIconDrawable(null);
        toggle.setEnabled(change != null);
        toggle.setOnCheckedChangeListener((v, desired) -> {
            if (desired == enabled) return;
            v.setChecked(enabled);
            if (change != null) change.run();
        });
        bar.addView(toggle);
        divider(0);
    }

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
