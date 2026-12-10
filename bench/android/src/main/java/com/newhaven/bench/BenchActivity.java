package com.newhaven.bench;

import android.Manifest;
import android.app.Activity;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.os.*;
import android.widget.*;
import java.util.Arrays;

public final class BenchActivity extends Activity {
    private final HandlerThread thread = new HandlerThread("GateBench");
    private Handler worker;
    private PhoneIdentity identity;
    private BenchLink link;
    private TextView status;
    private Button run, share;
    private CheckBox small, wrong;
    private boolean running;

    private TextView text(LinearLayout parent, String value, int size) {
        TextView label = new TextView(this);
        label.setText(value);
        label.setTextSize(size);
        label.setPadding(0, 16, 0, 16);
        parent.addView(label);
        return label;
    }

    @Override protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        thread.start();
        worker = new Handler(thread.getLooper());
        ScrollView scroll = new ScrollView(this);
        LinearLayout content = new LinearLayout(this);
        content.setOrientation(LinearLayout.VERTICAL);
        int margin = (int) (24 * getResources().getDisplayMetrics().density);
        content.setPadding(margin, margin, margin, margin);
        scroll.addView(content);
        setContentView(scroll);
        text(content, getString(R.string.app_name), 28);
        text(content, getString(R.string.purpose), 16);
        TextView storage = text(content, getString(R.string.preparing), 18);
        TextView fingerprint = text(content, "", 14);
        fingerprint.setTextIsSelectable(true);
        share = new Button(this);
        share.setText(getString(R.string.share));
        share.setEnabled(false);
        share.setOnClickListener(v -> startActivity(Intent.createChooser(new Intent(Intent.ACTION_SEND)
                .setType("text/plain").putExtra(Intent.EXTRA_TEXT, identity.pem), getString(R.string.share))));
        content.addView(share);
        text(content, getString(R.string.options), 18);
        small = new CheckBox(this);
        small.setText(getString(R.string.small));
        content.addView(small);
        wrong = new CheckBox(this);
        wrong.setText(getString(R.string.wrong_pin));
        content.addView(wrong);
        run = new Button(this);
        run.setText(getString(R.string.test));
        run.setEnabled(false);
        run.setOnClickListener(v -> {
            if (running) cancel();
            else requestOrStart();
        });
        content.addView(run);
        status = text(content, "", 17);
        status.setAccessibilityLiveRegion(android.view.View.ACCESSIBILITY_LIVE_REGION_POLITE);
        worker.post(() -> {
            try {
                PhoneIdentity prepared = new PhoneIdentity(getApplicationContext());
                runOnUiThread(() -> {
                    identity = prepared;
                    storage.setText(getString(R.string.key_label, prepared.storage));
                    fingerprint.setText(prepared.fingerprint);
                    status.setText(getString(R.string.prepare_board));
                    share.setEnabled(true);
                    run.setEnabled(true);
                });
            } catch (Exception error) {
                runOnUiThread(() -> storage.setText(getString(R.string.key_failed, error.getMessage())));
            }
        });
    }

    private void requestOrStart() {
        String[] permissions = Build.VERSION.SDK_INT >= 31
                ? new String[]{Manifest.permission.BLUETOOTH_SCAN, Manifest.permission.BLUETOOTH_CONNECT}
                : new String[]{Manifest.permission.ACCESS_FINE_LOCATION};
        for (String permission : permissions) {
            if (checkSelfPermission(permission) != PackageManager.PERMISSION_GRANTED) {
                requestPermissions(permissions, 1);
                return;
            }
        }
        boolean limited = small.isChecked(), mismatch = wrong.isChecked();
        display(true, "Looking for D5-Bench…");
        worker.post(() -> {
            link = new BenchLink(getApplicationContext(), worker, limited,
                    message -> runOnUiThread(() -> display(false, message)));
            link.start(identity, mismatch);
        });
    }

    @Override public void onRequestPermissionsResult(int request, String[] permissions, int[] grants) {
        super.onRequestPermissionsResult(request, permissions, grants);
        if (request != 1) return;
        if (grants.length == permissions.length && grants.length > 0 &&
                Arrays.stream(grants).allMatch(value -> value == PackageManager.PERMISSION_GRANTED)) requestOrStart();
        else status.setText(getString(R.string.permission));
    }

    private void display(boolean active, String message) {
        running = active;
        small.setEnabled(!active);
        wrong.setEnabled(!active);
        share.setEnabled(!active);
        run.setText(active ? getString(R.string.cancel) : getString(R.string.test));
        status.setText(message);
    }

    private void cancel() { worker.post(() -> { if (link != null) link.finish("Test cancelled."); }); }
    @Override protected void onStop() { cancel(); super.onStop(); }
    @Override protected void onDestroy() { thread.quitSafely(); super.onDestroy(); }
}
