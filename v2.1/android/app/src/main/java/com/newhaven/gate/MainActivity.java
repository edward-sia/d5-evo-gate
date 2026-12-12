package com.newhaven.gate;

import static com.newhaven.gate.AccessProtocol.*;

import android.content.ClipData;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.graphics.Bitmap;
import android.os.Bundle;
import android.os.Handler;
import android.os.HandlerThread;
import android.text.InputType;
import android.os.SystemClock;
import android.text.Editable;
import android.text.TextWatcher;
import android.view.Gravity;
import android.view.LayoutInflater;
import static com.newhaven.gate.R.color.*;
import static com.newhaven.gate.R.drawable.*;
import android.view.View;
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
import java.util.Date;
import java.util.UUID;

public final class MainActivity extends AppCompatActivity {
    private static final String GRACE = "Legacy is on. Older apps can still use the shared phrase after individual access is removed.";
    private enum Page { HOME, SETTINGS, PHONE, REQUEST, ADVANCED, SETUP, DEVICES, DEVICE, ADD, REVIEW, LEGACY }
    private final HandlerThread thread = new HandlerThread("Newhaven access");
    private final AccessState state = new AccessState();
    private Handler worker;
    private DeviceIdentity identity;
    private SharedPreferences prefs;
    private AccessClient client;
    private GateDiscovery discovery;
    private int generation;
    private boolean foreground, preparing;
    private Page page = Page.HOME;
    private String notice = "";
    private String selected;
    private String draftQR, draftLabel = "", draftUnit = "";
    private Enrollment draft;
    private Bitmap image;
    private NewhavenViews ui;
    private Page codeOrigin = Page.HOME, listDestination = Page.DEVICES;
    private Device updatingDevice;
    private boolean senderConfirmed;
    private long waitUntil;
    private final Handler main = new Handler(android.os.Looper.getMainLooper());
    private final Runnable tick = () -> {
        if (foreground && page == Page.HOME && client == null) {
            if (waitSeconds() == 0 && notice.equals("Request accepted")) notice = "";
            render();
        }
    };
    private EditText label, unit;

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
                    try (var source = openFileInput("phone.cer");
                         var destination = getContentResolver().openOutputStream(uri, "wt")) {
                        if (destination == null) throw new java.io.IOException("No file destination");
                        byte[] buffer = new byte[1024];
                        int count;
                        while ((count = source.read(buffer)) != -1) destination.write(buffer, 0, count);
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
            draftQR = saved.getString("request");
            draftLabel = saved.getString("label", "");
            draftUnit = saved.getString("unit", "");
        }
        getOnBackPressedDispatcher().addCallback(this, new OnBackPressedCallback(true) {
            @Override public void handleOnBackPressed() {
                back();
            }
        });
        if (saved != null) waitUntil = saved.getLong("waitUntil");
        prepareIdentity(false);
    }

    @Override protected void onStart() { foreground = true; super.onStart(); }

    @Override protected void onSaveInstanceState(Bundle out) {
        saveFields();
        out.putLong("waitUntil", waitUntil);
        out.putString("request", draftQR);
        out.putString("label", draftLabel);
        out.putString("unit", draftUnit);
        super.onSaveInstanceState(out);
    }

    @Override protected void onStop() {
        foreground = false;
        saveFields();
        closeClient();
        state.clear();
        main.removeCallbacks(tick);
        senderConfirmed = false;
        updatingDevice = null;
        if (page != Page.REQUEST && page != Page.SETUP) page = Page.HOME;
        show("");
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
                    prefs = getSharedPreferences(loaded.scope(), MODE_PRIVATE);
                    preparing = false;
                    String saved = draftQR;
                    draftQR = null;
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
            page = Page.HOME;
            updatingDevice = null;
            state.clear();
            notice = "";
            send(AccessProtocol.status(UUID.randomUUID(), identity.gateId));
        }
    }

    private void send(Request request) {
        if (!foreground || client != null) return;
        int pending = prefs.getInt("pending", 0);
        if (!AccessState.mayStart(pending, request.operation())) {
            show("Resolve the previous request before continuing.");
            return;
        }
        if (!hasPermissions()) {
            // Permission completion refreshes status only. The user must explicitly
            // choose any movement or management action again.
            permissions.launch(BlePermissionPolicy.requiredRuntimePermissions(android.os.Build.VERSION.SDK_INT));
            return;
        }
        if (request.needsReceipt()) {
            if (!prefs.edit().putInt("pending", request.operation())
                    .putString("target", request.target() == null ? "" : hex(request.target()))
                    .putLong("baseRevision", request.revision())
                    .putBoolean("desiredEnabled", request.desiredEnabled()).commit()) {
                show("Could not record this request locally. Check available storage.");
                return;
            }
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
        selected = null;
        updatingDevice = null;
        if (client != null) client.cancel();
        worker.post(discovery::stop);
        client = null;
    }

    private void cancel() {
        closeClient();
        state.clear();
        page = Page.HOME;
        show("Connection cancelled.");
    }

    private void clearPending() {
        prefs.edit().remove("pending").remove("target").remove("baseRevision").remove("desiredEnabled").apply();
    }

    private void complete(Request request, AccessClient.Outcome outcome) {
        Reply reply = outcome.receipt();
        // Keep management intent until a complete authenticated roster confirms
        // the expected transition, even if the activity closes during readback.
        boolean awaitingRoster = request.changesAccess() && reply != null && reply.result() == OK;
        boolean storageUnknown = reply != null && reply.result() == STORAGE;
        if (request.needsReceipt() && !outcome.uncertain() && !awaitingRoster && !storageUnknown)
            clearPending();
        if (reply == null || reply.result() != OK) {
            state.clear();
            page = updatingDevice != null && pendingMutation() ? Page.DEVICE : Page.HOME;
            if (page == Page.HOME) updatingDevice = null;
            if (reply != null && reply.grace()) prefs.edit().putBoolean("legacy", true).apply();
            if (reply != null && (reply.result() == DENIED || reply.result() == REVOKED))
                prefs.edit().remove("confirmed").putInt("role", reply.role()).apply();
            show(reply == null ? outcome.error() : AccessState.resultMessage(reply.result()));
            return;
        }
        try {
            state.accept(request, reply);
        } catch (IllegalArgumentException error) {
            state.clear();
            page = Page.HOME;
            show(error.getMessage());
            return;
        }
        String role = state.owner() ? "Owner" : state.role == DISABLED ? "Access disabled" : "Pedestrian access";
        prefs.edit().putInt("role", state.role).putString("confirmed", role + " · " + java.text.DateFormat.getDateTimeInstance().format(new Date()))
                .putBoolean("legacy", state.grace).apply();
        switch (request.operation()) {
            case STATUS -> {
                notice = "";
                if (state.owner() && (draft != null || pendingMutation())) loadList(Page.DEVICES);
                else {
                    if (!state.owner()) clearDraft();
                    render();
                }
            }
            case PED -> {
                waitUntil = SystemClock.elapsedRealtime() + 5000;
                show("Request accepted");
            }
            case LIST -> {
                if (!state.complete()) {
                    send(list(UUID.randomUUID(), identity.gateId, state.revision, state.cursor()));
                    return;
                }
                page = listDestination;
                updatingDevice = null;
                notice = "";
                if (pendingMutation()) {
                    int operation = prefs.getInt("pending", 0);
                    String target = prefs.getString("target", "");
                    boolean matches = state.matchesChange(operation, target, prefs.getLong("baseRevision", 0),
                            prefs.getBoolean("desiredEnabled", false));
                    // Only the refreshed roster establishes current rights.
                    if (operation == SET_LEGACY) {
                        page = state.canShowLegacy() ? Page.LEGACY : Page.SETTINGS;
                        notice = state.canShowLegacy() ? "" : "Legacy control unavailable";
                    } else {
                        Device current = state.find(target);
                        if (operation == SET_ENABLED && current != null) {
                            selected = target;
                            page = Page.DEVICE;
                        }
                        String status = current == null ? "Absent" : current.enabled() ? "Enabled" : "Disabled";
                        notice = target.length() == 64 ? "Request " + target.substring(0, 12) + " · " + status
                                : "Check current devices";
                    }
                    if (matches) {
                        clearPending();
                        notice = switch (operation) {
                            case GRANT -> "Access granted";
                            case DELETE -> "Device deleted";
                            default -> "";
                        };
                    }
                    clearDraft();
                }
                if (draft != null) {
                    switch (state.review(draft)) {
                        case ADD -> page = Page.REVIEW;
                        case EXISTING -> {
                            selected = hex(draft.id());
                            clearDraft();
                            page = Page.DEVICE;
                        }
                        case FULL -> {
                            clearDraft();
                            notice = "Device list full · Delete a device first";
                        }
                    }
                }
                render();
            }
            case GRANT, DELETE, SET_ENABLED, SET_LEGACY -> {
                clearDraft();
                notice = "Checking devices…";
                loadList(request.operation() == SET_LEGACY ? Page.LEGACY : Page.DEVICES);
            }
            default -> throw new IllegalStateException("Unknown operation");
        }
    }

    private boolean pendingMutation() {
        int pending = prefs.getInt("pending", 0);
        return pending == GRANT || pending == DELETE || pending == SET_ENABLED || pending == SET_LEGACY;
    }

    private void loadList(Page destination) {
        if (!state.owner()) return;
        listDestination = destination;
        if (updatingDevice == null) page = destination;
        send(list(UUID.randomUUID(), identity.gateId, 0, 0));
    }

    private void clearDraft() {
        senderConfirmed = false;
        draft = null;
        draftQR = null;
        draftLabel = draftUnit = "";
        label = unit = null;
    }

    private void home() {
        clearDraft();
        updatingDevice = null;
        page = Page.HOME;
        show("");
    }

    private void importRequest(String value) {
        if (isDestroyed()) return;
        draftQR = value;
        if (identity == null) return;
        try {
            draft = parseQR(value, identity.gateId);
            if (java.security.MessageDigest.isEqual(draft.id(), identity.phoneId))
                throw new IllegalArgumentException("This request belongs to this phone. Choose a tenant’s request.");
            senderConfirmed = false;
            page = Page.HOME;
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
                var uri = RequestImage.share(getApplicationContext(), current, id);
                runOnUiThread(() -> {
                    if (!foreground) return;
                    Intent send = new Intent(Intent.ACTION_SEND).setType("image/png")
                            .putExtra(Intent.EXTRA_STREAM, uri).addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
                    send.setClipData(ClipData.newRawUri("Newhaven request", uri));
                    startActivity(Intent.createChooser(send, "Share request"));
                });
            } catch (Exception error) {
                runOnUiThread(() -> show("Could not share this request. Try again."));
            }
        });
    }


    private int pending() { return prefs.getInt("pending", 0); }

    private int knownRole() {
        return prefs.getInt("role", AccessPresentation.previousRole(prefs.getString("confirmed", "")));
    }

    private String roleLabel() {
        return switch (knownRole()) {
            case OWNER -> "Admin";
            case TENANT -> "Tenant";
            case DISABLED -> "Disabled";
            case NONE -> "New phone";
            default -> "Unchecked";
        };
    }

    private String lastConfirmed() {
        String previous = prefs.getString("confirmed", "").replace("Owner · ", "Admin · ")
                .replace("Pedestrian access · ", "Tenant · ");
        return previous.isEmpty() ? "" : "Last confirmed · " + previous;
    }

    private int waitSeconds() {
        return AccessPresentation.waitSeconds(waitUntil, SystemClock.elapsedRealtime());
    }

    private void show(String message) { notice = message; render(); }
    private void go(Page next) { page = next; show(""); }

    private Page parent() {
        return switch (page) {
            case PHONE, DEVICES, LEGACY -> Page.SETTINGS;
            case ADVANCED -> Page.PHONE;
            case SETUP -> Page.ADVANCED;
            case REQUEST -> codeOrigin;
            case DEVICE, REVIEW, ADD -> Page.DEVICES;
            default -> Page.HOME;
        };
    }

    private void back() {
        if (client != null) { cancel(); return; }
        if (page == Page.HOME && draftQR == null) { finish(); return; }
        Page next = parent();
        if (page == Page.REVIEW) clearDraft();
        updatingDevice = null;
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
        ui.header(page == Page.HOME, identity == null || client != null ? null :
                () -> { if (page == Page.HOME) go(Page.SETTINGS); else home(); });
        if (identity == null) {
            ui.feedback(notice);
            if (!preparing) ui.primary("Retry key setup", nh_refresh, () -> prepareIdentity(false));
            return;
        }
        if (prefs.getBoolean("legacy", false)) ui.warning(GRACE);
        int inFlight = client == null ? 0 : client.operation();
        if (AccessPresentation.warnMovement(pending(), inFlight)) {
            ui.warning(AccessState.uncertain(PED));
            MaterialButton acknowledge = ui.button("I checked the gate", 0, nh_soft, nh_link, () -> {
                if (client != null || pending() != PED) return;
                clearPending();
                show("");
            });
            acknowledge.setEnabled(client == null);
            if (client != null) acknowledge.setAlpha(.55f);
        }
        if (client != null) {
            if (updatingDevice != null) ui.deviceDetails(updatingDevice, "Updating…", null);
            else if (inFlight == PED) {
                ui.illustration(false);
                ui.space();
                ui.pedestrian("Sending…", false, () -> {});
            } else ui.feedback(notice.isEmpty() ? "Checking…" : notice);
            ui.link("Cancel", 0, this::cancel);
            return;
        }
        if (page != Page.HOME && page != Page.SETTINGS) {
            ui.back(switch (parent()) {
                case SETTINGS -> "Settings";
                case PHONE -> "This phone";
                case ADVANCED -> "Advanced";
                case DEVICES -> "Devices";
                default -> "Gate";
            }, this::back);
        }
        if (pendingMutation()) {
            String message = pending() == SET_LEGACY
                    ? "Legacy " + (prefs.getBoolean("desiredEnabled", false) ? "On" : "Off") +
                    " unconfirmed. Older apps may still have access." : AccessState.uncertain(pending());
            ui.warning(message);
            ui.link("Refresh", nh_refresh, this::connect);
            if (!state.owner() || state.complete()) ui.link("Dismiss reminder", 0, this::confirmAbandon);
        }
        switch (page) {
            case HOME -> renderHome();
            case SETTINGS -> {
                ui.title("Settings");
                if (state.owner()) ui.row(nh_phone, "Devices", "", "", () -> loadList(Page.DEVICES));
                ui.row(nh_finger, "This phone", "", roleLabel(), () -> go(Page.PHONE));
                if (state.hasLegacyControl()) ui.row(nh_history, "Legacy access", "", state.grace ? "On" : "Off",
                        () -> loadList(Page.LEGACY));
                ui.space();
                try {
                    ui.feedback("Newhaven " + getPackageManager().getPackageInfo(getPackageName(), 0).versionName);
                } catch (PackageManager.NameNotFoundException ignored) {
                    ui.feedback("Newhaven");
                }
            }
            case PHONE -> {
                ui.title("This phone");
                ui.body(roleLabel());
                ui.requestId(identity.phoneId);
                ui.row(nh_refresh, "Check access", "", "", this::connect);
                ui.row(ic_scan_qr, "Request code", "", "", this::openCode);
                ui.row(nh_advanced, "Advanced", "", "", () -> go(Page.ADVANCED));
                if (!lastConfirmed().isEmpty()) ui.body(lastConfirmed());
            }
            case REQUEST -> renderRequest();
            case ADVANCED -> {
                ui.title("Advanced");
                if (AccessPresentation.showSetup(knownRole()))
                    ui.row(nh_key, "Admin setup & recovery", "", "", () -> go(Page.SETUP));
                if (canReplaceKey())
                    ui.row(nh_refresh, "Replace phone key", "", "", this::confirmReplacement);
            }
            case SETUP -> {
                if (!AccessPresentation.showSetup(knownRole())) { home(); return; }
                ui.title("Admin setup & recovery");
                ui.body("Export this phone’s public certificate for USB setup or Admin replacement.");
                ui.body("Phone fingerprint · SHA-256");
                ui.body(hex(identity.phoneId)).setTextIsSelectable(true);
                ui.button("Export public certificate", nh_key, nh_soft, nh_link, () -> saveCertificate.launch("phone.cer"));
            }
            case DEVICES -> renderDevices();
            case DEVICE -> renderDevice();
            case ADD -> renderAdd();
            case REVIEW -> renderReview();
            case LEGACY -> renderLegacy();
        }
        if (!notice.isEmpty()) ui.feedback(notice);
    }

    private void renderHome() {
        if (draft != null) {
            ui.title("Review request");
            ui.requestId(draft.id());
            ui.primary("Check access", nh_refresh, this::connect);
            ui.link("Discard request", 0, this::home);
        } else if (knownRole() == DISABLED) {
            ui.title("Access disabled");
            ui.body("Ask your Admin to restore access.");
            ui.primary("Check access", nh_refresh, this::connect);
            if (notice.isEmpty()) ui.feedback(lastConfirmed());
        } else if (knownRole() == NONE || knownRole() == AccessPresentation.UNKNOWN) {
            ui.join(notice.isEmpty() && knownRole() == AccessPresentation.UNKNOWN, this::openCode, this::connect);
        } else {
            if (pending() != 0) return;
            if (!state.canPulse()) {
                ui.illustration(false);
                ui.space();
                ui.primary("Check access", nh_refresh, this::connect);
            } else {
                int wait = waitSeconds();
                ui.daily(wait, () -> {
                    if (AccessPresentation.canMove(state, pending(), waitSeconds()))
                        send(ped(UUID.randomUUID(), identity.gateId, state.token));
                });
                if (wait > 0) main.postDelayed(tick, Math.max(1, waitUntil - SystemClock.elapsedRealtime() - (wait - 1) * 1000L));
            }
            if (notice.isEmpty()) ui.feedback(state.canPulse() ? "" : lastConfirmed());
        }
    }

    private void openCode() {
        codeOrigin = page;
        go(Page.REQUEST);
    }

    private void renderRequest() {
        ui.title("Request code");
        if (image == null) {
            DeviceIdentity current = identity;
            worker.post(() -> {
                try {
                    Bitmap bitmap = RequestImage.render(current);
                    runOnUiThread(() -> {
                        if (page == Page.REQUEST && current == identity) { image = bitmap; render(); }
                    });
                } catch (Exception error) {
                    runOnUiThread(() -> {
                        if (page == Page.REQUEST && current == identity) {
                            page = Page.HOME;
                            show("Could not create the request image.");
                        }
                    });
                }
            });
        } else {
            ImageView code = new ImageView(this);
            // Display only the square code. Keep the ID caption in the shared PNG.
            code.setImageBitmap(Bitmap.createBitmap(image, 0, 0, image.getWidth(), image.getWidth()));
            code.setAdjustViewBounds(true);
            code.setMaxWidth(ui.dp(340));
            code.setContentDescription("Newhaven request QR code");
            ui.add(code, 16);
            LinearLayout.LayoutParams p = (LinearLayout.LayoutParams) code.getLayoutParams();
            p.width = -2;
            p.gravity = Gravity.CENTER_HORIZONTAL;
            ui.requestId(identity.phoneId);
            ui.primary("Share request", nh_share, this::share);
        }
    }

    private void renderLegacy() {
        ui.title("Legacy access");
        if (!state.canShowLegacy()) { ui.body("Legacy control unavailable"); return; }
        long revision = state.revision;
        boolean current = state.grace;
        ui.body("Shared access for older apps · " + (current ? "On" : "Off"));
        if (pending() != 0) return;
        ui.button(current ? "Turn off" : "Turn on", nh_history, nh_soft, nh_link, () -> {
            Runnable change = () -> {
                if (page == Page.LEGACY && state.canShowLegacy() && state.revision == revision &&
                        state.grace == current && pending() == 0)
                    send(setLegacy(UUID.randomUUID(), identity.gateId, revision, !current));
            };
            if (current) change.run();
            else new MaterialAlertDialogBuilder(this).setTitle("Allow shared access?")
                    .setMessage("Older apps can still use the shared phrase after you disable or delete a phone.")
                    .setNegativeButton("Cancel", null)
                    .setPositiveButton("Turn on Legacy access", (dialog, which) -> change.run()).show();
        });
    }

    private void renderDevices() {
        ui.title("Devices");
        if (!state.complete()) { ui.primary("Check access", nh_refresh, this::connect); return; }
        ui.body(state.count() + " of " + MAX_TENANTS + " tenants");
        if (pending() == 0) ui.primary(getString(R.string.add_device_title), nh_plus, () -> go(Page.ADD));
        for (Device device : state.roster()) {
            ui.row(nh_phone, device.label(), device.unit().isEmpty() ? "" : "Unit " + device.unit(),
                    device.enabled() ? "Enabled" : "Disabled", () -> {
                        selected = hex(device.id());
                        go(Page.DEVICE);
                    });
        }
        if (state.count() == 0) ui.body("No tenant phones are enrolled.");
        ui.link("Refresh", nh_refresh, () -> loadList(Page.DEVICES));
    }

    private void renderDevice() {
        Device device = state.find(selected);
        if (device == null) {
            if (updatingDevice != null && pendingMutation())
                ui.deviceDetails(updatingDevice, "Last confirmed · " + (updatingDevice.enabled() ? "Enabled" : "Disabled"), null);
            else ui.primary("Check access", nh_refresh, this::connect);
            return;
        }
        ui.deviceDetails(device, device.enabled() ? "Enabled" : "Disabled", pending() != 0 ? null : () -> {
            if (state.find(selected) != device || client != null || pending() != 0) return;
            updatingDevice = device;
            send(setEnabled(UUID.randomUUID(), identity.gateId, state.revision, device.id(), !device.enabled()));
        });
        if (pending() == 0) {
            ui.removeAction(() -> confirmDelete(device));
        }
    }

    private void renderAdd() {
        ui.title(getString(R.string.add_device_title));
        View choices = LayoutInflater.from(this).inflate(R.layout.dialog_add_device, ui, false);
        ui.add(choices, 16);
        choices.findViewById(R.id.scan_request).setOnClickListener(v ->
                scanner.launch(new ScanOptions().setDesiredBarcodeFormats(ScanOptions.QR_CODE)
                        .setPrompt("Scan a Newhaven access request").setBeepEnabled(false).setOrientationLocked(false)));
        choices.findViewById(R.id.import_request).setOnClickListener(v -> picker.launch(new String[]{"image/*"}));
    }

    private void confirmAbandon() {
        new MaterialAlertDialogBuilder(this).setTitle("Dismiss local reminder?")
                .setMessage("The gate may have saved the change. Dismissing this reminder cannot undo it. " +
                        "If you lost Admin access, ask the current Admin to check the device list.")
                .setNegativeButton("Keep reminder", null)
                .setPositiveButton("Dismiss unverified change", (dialog, which) -> {
                    if (!pendingMutation() || (state.owner() && !state.complete())) return;
                    clearPending();
                    clearDraft();
                    page = state.complete() ? Page.DEVICES : Page.HOME;
                    show("Reminder dismissed · Outcome unknown");
                }).show();
    }

    private boolean canReplaceKey() {
        return identity != null && AccessPresentation.canReplaceKey(state, pending(), client != null);
    }

    private void confirmReplacement() {
        new MaterialAlertDialogBuilder(this).setTitle("Replace phone key?")
                .setMessage("If this is still the Admin phone, you will need USB recovery and your recovery code to regain Admin access. A new tenant key needs approval. Remove old grants separately.")
                .setNegativeButton("Keep current key", null)
                .setPositiveButton("Replace key", (dialog, which) -> {
                    if (!foreground || page != Page.ADVANCED || !canReplaceKey()) return;
                    clearDraft();
                    page = Page.HOME;
                    prepareIdentity(true);
                }).show();
    }

    private String describe(Device device) {
        return device.label() + (device.unit().isEmpty() ? "" : " · Unit " + device.unit()) +
                "\nRequest ID " + requestID(device.id());
    }

    private EditText field(String hint, String initial) {
        EditText input = new EditText(this);
        input.setHint(hint);
        input.setContentDescription(hint);
        input.setText(initial);
        input.setSingleLine(true);
        input.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_CAP_SENTENCES);
        input.setTextColor(getColor(nh_ink));
        input.setHintTextColor(getColor(nh_sub));
        ui.add(input, 12);
        return input;
    }

    private void saveFields() {
        if (label != null) draftLabel = label.getText().toString();
        if (unit != null) draftUnit = unit.getText().toString();
    }

    private void renderReview() {
        if (!state.complete() || draft == null || pending() != 0) {
            ui.primary("Check access", nh_refresh, this::connect);
            return;
        }
        ui.title("Review request");
        ui.requestId(draft.id());
        label = field("Device name", draftLabel);
        unit = field("Unit (optional)", draftUnit);
        CheckBox confirmed = ui.add(new CheckBox(this), 12);
        confirmed.setText("I confirmed the sender");
        confirmed.setTextColor(getColor(nh_ink));
        confirmed.setMinHeight(ui.dp(48));
        confirmed.setChecked(senderConfirmed);
        MaterialButton grant = ui.primary("Grant access", 0, () -> {
            saveFields();
            if (!state.complete() || pending() != 0 || !AccessPresentation.canGrant(draftLabel, senderConfirmed)) return;
            try {
                send(grant(UUID.randomUUID(), identity.gateId, state.revision, draft, draftLabel, draftUnit));
            } catch (IllegalArgumentException error) {
                show(error.getMessage());
            }
        });
        Runnable validate = () -> {
            boolean enabled = AccessPresentation.canGrant(label.getText().toString(), senderConfirmed);
            grant.setEnabled(enabled);
            grant.setAlpha(enabled ? 1 : .55f);
        };
        confirmed.setOnCheckedChangeListener((v, checked) -> {
            senderConfirmed = checked;
            validate.run();
        });
        label.addTextChangedListener(new TextWatcher() {
            public void beforeTextChanged(CharSequence s, int start, int count, int after) {}
            public void onTextChanged(CharSequence s, int start, int before, int count) {}
            public void afterTextChanged(Editable text) { validate.run(); }
        });
        validate.run();
        ui.link("Cancel", 0, this::back);
    }

    private void confirmDelete(Device device) {
        String legacy = state.grace ? "\n\n" + GRACE : "";
        new MaterialAlertDialogBuilder(this).setTitle("Delete device?")
                .setMessage(describe(device) + "\n\nAccess ends · New approval required" + legacy)
                .setNegativeButton("Cancel", null)
                .setPositiveButton("Delete", (dialog, which) -> {
                    if (state.find(selected) == device)
                        send(delete(UUID.randomUUID(), identity.gateId, state.revision, device.id()));
                }).show();
    }
}
