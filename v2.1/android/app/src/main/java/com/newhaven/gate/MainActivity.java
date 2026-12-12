package com.newhaven.gate;

import static com.newhaven.gate.AccessProtocol.*;

import android.content.pm.PackageManager;
import android.graphics.Bitmap;
import android.os.Bundle;
import android.os.Handler;
import android.os.HandlerThread;
import android.os.SystemClock;
import static com.newhaven.gate.R.color.*;
import static com.newhaven.gate.R.drawable.*;
import android.widget.*;
import androidx.activity.OnBackPressedCallback;
import androidx.activity.result.ActivityResultLauncher;
import androidx.activity.result.contract.ActivityResultContracts;
import androidx.appcompat.app.AppCompatActivity;
import androidx.core.content.ContextCompat;
import com.google.android.material.button.MaterialButton;
import com.google.android.material.dialog.MaterialAlertDialogBuilder;
import com.journeyapps.barcodescanner.ScanContract;
import com.journeyapps.barcodescanner.ScanOptions;
import java.util.UUID;

public final class MainActivity extends AppCompatActivity {
    private final HandlerThread thread = new HandlerThread("Newhaven access");
    private final GateSession session = new GateSession();
    private final AccessState state = session.state;
    private ReviewForm review = new ReviewForm(session);
    private Handler worker;
    private DeviceIdentity identity;
    private AccessJournal journal;
    private AccessClient client;
    private GateDiscovery discovery;
    private int generation;
    private boolean foreground, preparing;
    private Bitmap image;
    private NewhavenViews ui;
    private final Handler main = new Handler(android.os.Looper.getMainLooper());
    private final Runnable tick = () -> {
        if (foreground && session.page == Page.HOME && client == null) {
            if (waitSeconds() == 0 && session.notice.equals("Request accepted")) session.notice = "";
            render();
        }
    };

    private final ActivityResultLauncher<String[]> permissions = registerForActivityResult(
            new ActivityResultContracts.RequestMultiplePermissions(), ignored -> {
                if (hasPermissions()) connect();
                else show(BlePermissionPolicy.deniedPermissionMessage(android.os.Build.VERSION.SDK_INT));
            });
    private final ActivityResultLauncher<String[]> picker = registerForActivityResult(
            new ActivityResultContracts.OpenDocument(), uri -> {
                if (uri == null) { show("Import cancelled."); return; }
                worker.post(() -> {
                    try {
                        String code = RequestImage.read(getApplicationContext(), uri);
                        runOnUiThread(() -> importRequest(code));
                    } catch (Exception error) {
                        runOnUiThread(() -> show("Could not read a request. Select the original QR image or scan it."));
                    }
                });
            });
    private final ActivityResultLauncher<String> saveCertificate = registerForActivityResult(
            new ActivityResultContracts.CreateDocument("application/pkix-cert"), uri -> {
                if (uri == null) return;
                worker.post(() -> {
                    try {
                        RequestFiles.exportCertificate(this, uri);
                    } catch (Exception error) {
                        runOnUiThread(() -> show("Could not save the certificate. Choose another location."));
                        return;
                    }
                    runOnUiThread(() -> show("Public certificate saved."));
                });
            });
    private final ActivityResultLauncher<ScanOptions> scanner = registerForActivityResult(
            new ScanContract(), result -> {
                if (result.getContents() == null) show("Scan cancelled or camera unavailable. You can import a saved image.");
                else importRequest(result.getContents());
            });

    @Override protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        thread.start();
        worker = new Handler(thread.getLooper());
        discovery = new GateDiscovery(worker);
        if (saved != null) {
            session.draftQR = saved.getString("request");
            session.draftLabel = saved.getString("label", "");
            session.draftUnit = saved.getString("unit", "");
        }
        getOnBackPressedDispatcher().addCallback(this, new OnBackPressedCallback(true) {
            @Override public void handleOnBackPressed() {
                back();
            }
        });
        if (saved != null) session.waitUntil = saved.getLong("waitUntil");
        prepareIdentity(false);
    }

    @Override protected void onStart() { foreground = true; super.onStart(); }

    @Override protected void onSaveInstanceState(Bundle out) {
        review.saveFields();
        out.putLong("waitUntil", session.waitUntil);
        out.putString("request", session.draftQR);
        out.putString("label", session.draftLabel);
        out.putString("unit", session.draftUnit);
        super.onSaveInstanceState(out);
    }

    @Override protected void onStop() {
        foreground = false;
        review.saveFields();
        closeClient();
        state.clear();
        main.removeCallbacks(tick);
        session.stopped();
        render();
        super.onStop();
    }

    @Override protected void onDestroy() {
        closeClient();
        main.removeCallbacks(tick);
        thread.quitSafely();
        super.onDestroy();
    }

    private void prepareIdentity(boolean replace) {
        preparing = true;
        state.clear();
        image = null;
        identity = null;
        show("Preparing this phone’s key…");
        worker.post(() -> {
            try {
                DeviceIdentity loaded = DeviceIdentity.load(getApplicationContext(), replace);
                runOnUiThread(() -> {
                    if (isDestroyed()) return;
                    identity = loaded;
                    journal = new AccessJournal(getSharedPreferences(loaded.scope(), MODE_PRIVATE));
                    preparing = false;
                    String saved = session.draftQR;
                    session.draftQR = null;
                    if (saved != null) importRequest(saved);
                    else show("");
                });
            } catch (Exception error) {
                runOnUiThread(() -> {
                    preparing = false;
                    show("Could not prepare this phone’s protected key. " + error.getMessage());
                });
            }
        });
    }

    private boolean hasPermissions() {
        for (String permission : BlePermissionPolicy.requiredRuntimePermissions(android.os.Build.VERSION.SDK_INT))
            if (ContextCompat.checkSelfPermission(this, permission) != PackageManager.PERMISSION_GRANTED) return false;
        return true;
    }

    private void connect() {
        if (identity != null && foreground && client == null) {
            session.page = Page.HOME;
            session.updatingDevice = null;
            state.clear();
            session.notice = "";
            send(AccessProtocol.status(UUID.randomUUID(), identity.gateId));
        }
    }

    private void send(Request request) {
        if (!foreground || client != null) return;
        int pending = journal.pending();
        if (!AccessState.mayStart(pending, request.operation())) {
            show("Resolve the previous request before continuing.");
            return;
        }
        if (!hasPermissions()) {
            permissions.launch(BlePermissionPolicy.requiredRuntimePermissions(android.os.Build.VERSION.SDK_INT));
            return;
        }
        if (request.needsReceipt() && !journal.record(request)) {
            show("Could not record this request locally. Check available storage.");
            return;
        }
        int attempt = ++generation;
        AccessClient active = new AccessClient(getApplicationContext(), worker, discovery, request,
                result -> runOnUiThread(() -> {
                    if (!foreground || attempt != generation) return;
                    client = null;
                    complete(request, result);
                }));
        client = active;
        render();
        DeviceIdentity current = identity;
        worker.post(() -> active.start(current));
    }

    private void closeClient() {
        ++generation;
        session.resetSelection();
        if (client != null) client.cancel();
        worker.post(discovery::stop);
        client = null;
    }

    private void cancel() {
        closeClient();
        session.cancelled();
        render();
    }

    private void complete(Request request, AccessClient.Outcome outcome) {
        Request next = session.complete(request, outcome.receipt(), outcome.error(), outcome.uncertain(),
                journal, identity.gateId, SystemClock::elapsedRealtime);
        if (session.draft == null) review = new ReviewForm(session);
        if (next == null) render();
        else send(next);
    }

    private void loadList(Page destination) {
        if (!state.owner()) return;
        send(session.loadList(destination, identity.gateId));
    }

    private void clearDraft() {
        session.clearDraft();
        review = new ReviewForm(session);
    }

    private void home() {
        clearDraft();
        session.updatingDevice = null;
        session.page = Page.HOME;
        show("");
    }

    private void importRequest(String value) {
        if (isDestroyed()) return;
        session.draftQR = value;
        if (identity == null) return;
        try {
            session.draft = parseQR(value, identity.gateId);
            if (java.security.MessageDigest.isEqual(session.draft.id(), identity.phoneId))
                throw new IllegalArgumentException("This request belongs to this phone. Choose a tenant’s request.");
            session.senderConfirmed = false;
            session.page = Page.HOME;
            if (foreground && state.owner() && client == null) loadList(Page.DEVICES);
            else show("Request imported. Check access to review it as Admin.");
        } catch (IllegalArgumentException error) {
            clearDraft();
            show(error.getMessage());
        }
    }

    private void share() {
        Bitmap current = image;
        String id = requestID(identity.phoneId);
        worker.post(() -> {
            try {
                var uri = RequestFiles.share(getApplicationContext(), current, id);
                runOnUiThread(() -> {
                    if (!foreground) return;
                    startActivity(RequestFiles.chooser(uri));
                });
            } catch (Exception error) {
                runOnUiThread(() -> show("Could not share this request. Try again."));
            }
        });
    }

    private int waitSeconds() {
        return AccessPresentation.waitSeconds(session.waitUntil, SystemClock.elapsedRealtime());
    }

    private void show(String message) { session.notice = message; render(); }
    private void go(Page next) { session.page = next; show(""); }

    private void back() {
        if (client != null) { cancel(); return; }
        if (session.page == Page.HOME && session.draftQR == null) { finish(); return; }
        Page next = session.parent();
        if (session.page == Page.REVIEW) clearDraft();
        session.updatingDevice = null;
        if (next == Page.HOME || (next == Page.DEVICES && !state.complete())) home();
        else go(next);
    }

    private void render() {
        if (isDestroyed() || isFinishing()) return;
        main.removeCallbacks(tick);
        ScrollView scroll = new ScrollView(this);
        scroll.setFillViewport(true);
        scroll.setBackgroundColor(getColor(nh_paper));
        getWindow().setStatusBarColor(getColor(nh_paper));
        getWindow().setNavigationBarColor(getColor(nh_paper));
        ui = new NewhavenViews(this);
        scroll.addView(ui);
        setContentView(scroll);
        ui.header(session.page == Page.HOME, identity == null || client != null ? null :
                () -> { if (session.page == Page.HOME) go(Page.SETTINGS); else home(); });
        if (identity == null) {
            ui.feedback(session.notice);
            if (!preparing) ui.primary("Retry key setup", nh_refresh, () -> prepareIdentity(false));
            return;
        }
        if (journal.legacy()) ui.warning(OwnerScreens.GRACE);
        int inFlight = client == null ? 0 : client.operation();
        if (AccessPresentation.warnMovement(journal.pending(), inFlight)) {
            ui.warning(AccessPresentation.uncertain(PED));
            MaterialButton acknowledge = ui.button("I checked the gate", 0, nh_soft, nh_link, () -> {
                if (client != null || journal.pending() != PED) return;
                journal.clearPending();
                show("");
            });
            acknowledge.setEnabled(client == null);
            if (client != null) acknowledge.setAlpha(.55f);
        }
        if (client != null) {
            if (session.updatingDevice != null) ui.deviceDetails(session.updatingDevice, "Updating…", null);
            else if (inFlight == PED) {
                ui.illustration(false);
                ui.space();
                ui.pedestrian("Sending…", false, () -> {});
            } else ui.feedback(session.notice.isEmpty() ? "Checking…" : session.notice);
            ui.link("Cancel", 0, this::cancel);
            return;
        }
        if (session.page != Page.HOME && session.page != Page.SETTINGS) {
            ui.back(session.parent().backLabel(), this::back);
        }
        if (journal.pendingMutation()) {
            String message = journal.pending() == SET_LEGACY
                    ? "Legacy " + (journal.desiredEnabled() ? "On" : "Off") +
                    " unconfirmed. Older apps may still have access." : AccessPresentation.uncertain(journal.pending());
            ui.warning(message);
            ui.link("Refresh", nh_refresh, this::connect);
            if (!state.owner() || state.complete()) ui.link("Dismiss reminder", 0, this::confirmAbandon);
        }
        var phone = new PhoneScreens(ui, session, journal, this::go);
        var owner = new OwnerScreens(ui, session, journal, this::go, this::connect, this::confirm);
        switch (session.page) {
            case HOME -> phone.home(this::connect, this::home, this::openCode, this::waitSeconds,
                    this::move, this::scheduleTick);
            case SETTINGS -> phone.settings(this::loadList);
            case PHONE -> phone.phone(identity.phoneId, this::connect, this::openCode);
            case REQUEST -> renderRequest(phone);
            case ADVANCED -> phone.advanced(canReplaceKey(), this::confirmReplacement);
            case SETUP -> {
                if (!AccessPresentation.showSetup(journal.knownRole())) { home(); return; }
                phone.setup(identity.phoneId, () -> saveCertificate.launch("phone.cer"));
            }
            case DEVICES -> owner.devices(() -> loadList(Page.DEVICES));
            case DEVICE -> owner.device(() -> client != null, () -> identity.gateId, this::send);
            case ADD -> owner.add(
                    () -> scanner.launch(new ScanOptions().setDesiredBarcodeFormats(ScanOptions.QR_CODE)
                            .setPrompt("Scan a Newhaven access request").setBeepEnabled(false).setOrientationLocked(false)),
                    () -> picker.launch(new String[]{"image/*"}));
            case REVIEW -> renderReview();
            case LEGACY -> owner.legacy(() -> identity.gateId, this::send);
        }
        if (!session.notice.isEmpty()) ui.feedback(session.notice);
    }

    private void move() {
        if (AccessPresentation.canMove(state, journal.pending(), waitSeconds()))
            send(ped(UUID.randomUUID(), identity.gateId, state.token));
    }

    private void scheduleTick(int wait) {
        main.postDelayed(tick, Math.max(1, session.waitUntil - SystemClock.elapsedRealtime() - (wait - 1) * 1000L));
    }

    private void openCode() {
        session.codeOrigin = session.page;
        go(Page.REQUEST);
    }

    private void renderRequest(PhoneScreens phone) {
        ui.title("Request code");
        if (image == null) {
            DeviceIdentity current = identity;
            worker.post(() -> {
                try {
                    Bitmap bitmap = RequestImage.render(current);
                    runOnUiThread(() -> {
                        if (session.page == Page.REQUEST && current == identity) { image = bitmap; render(); }
                    });
                } catch (Exception error) {
                    runOnUiThread(() -> {
                        if (session.page == Page.REQUEST && current == identity) {
                            session.page = Page.HOME;
                            show("Could not create the request image.");
                        }
                    });
                }
            });
        } else {
            phone.code(image, identity.phoneId, this::share);
        }
    }

    private void confirm(String title, String message, String positive, Runnable action) {
        new MaterialAlertDialogBuilder(this).setTitle(title)
                .setMessage(message)
                .setNegativeButton("Cancel", null)
                .setPositiveButton(positive, (dialog, which) -> action.run()).show();
    }

    private void confirmAbandon() {
        new MaterialAlertDialogBuilder(this).setTitle("Dismiss local reminder?")
                .setMessage("The gate may have saved the change. Dismissing this reminder cannot undo it. " +
                        "If you lost Admin access, ask the current Admin to check the device list.")
                .setNegativeButton("Keep reminder", null)
                .setPositiveButton("Dismiss unverified change", (dialog, which) -> {
                    if (!journal.pendingMutation() || (state.owner() && !state.complete())) return;
                    journal.clearPending();
                    clearDraft();
                    session.page = state.complete() ? Page.DEVICES : Page.HOME;
                    show("Reminder dismissed · Outcome unknown");
                }).show();
    }

    private boolean canReplaceKey() {
        return identity != null && AccessPresentation.canReplaceKey(state, journal.pending(), client != null);
    }

    private void confirmReplacement() {
        new MaterialAlertDialogBuilder(this).setTitle("Replace phone key?")
                .setMessage("If this is still the Admin phone, you will need USB recovery and your recovery code to regain Admin access. A new tenant key needs approval. Remove old grants separately.")
                .setNegativeButton("Keep current key", null)
                .setPositiveButton("Replace key", (dialog, which) -> {
                    if (!foreground || session.page != Page.ADVANCED || !canReplaceKey()) return;
                    clearDraft();
                    session.page = Page.HOME;
                    prepareIdentity(true);
                }).show();
    }

    private void renderReview() {
        if (!state.complete() || session.draft == null || journal.pending() != 0) {
            ui.primary("Check access", nh_refresh, this::connect);
            return;
        }
        review.render(ui, () -> {
            review.saveFields();
            if (!state.complete() || journal.pending() != 0 || !AccessPresentation.canGrant(session.draftLabel, session.senderConfirmed)) return;
            try {
                send(grant(UUID.randomUUID(), identity.gateId, state.revision, session.draft, session.draftLabel, session.draftUnit));
            } catch (IllegalArgumentException error) {
                show(error.getMessage());
            }
        }, this::back);
    }
}
