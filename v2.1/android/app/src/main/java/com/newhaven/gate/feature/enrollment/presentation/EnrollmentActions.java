package com.newhaven.gate.feature.enrollment.presentation;

import static com.newhaven.gate.R.drawable.nh_share;
import static com.newhaven.gate.core.domain.Access.requestID;

import android.graphics.Bitmap;
import android.view.Gravity;
import android.widget.ImageView;
import android.widget.LinearLayout;
import androidx.activity.ComponentActivity;
import androidx.activity.result.ActivityResultLauncher;
import androidx.activity.result.contract.ActivityResultContracts;
import com.journeyapps.barcodescanner.ScanContract;
import com.journeyapps.barcodescanner.ScanOptions;
import com.newhaven.gate.core.domain.GateAccess;
import com.newhaven.gate.core.presentation.GateSession;
import com.newhaven.gate.core.presentation.NewhavenViews;
import com.newhaven.gate.feature.enrollment.data.RequestFiles;
import com.newhaven.gate.feature.enrollment.data.RequestImage;
import com.newhaven.gate.navigation.Page;
import java.util.concurrent.Executor;
import java.util.function.BooleanSupplier;
import java.util.function.Consumer;
import java.util.function.Supplier;

public final class EnrollmentActions {
    private final ComponentActivity activity;
    private final GateSession session;
    private final Executor worker;
    private final Runnable render;
    private final ActivityResultLauncher<String[]> picker;
    private final ActivityResultLauncher<String> saveCertificate;
    private final ActivityResultLauncher<ScanOptions> scanner;
    private Bitmap image;

    public EnrollmentActions(ComponentActivity activity, GateSession session, Executor worker,
                             Consumer<String> importRequest, Runnable render) {
        this.activity = activity;
        this.session = session;
        this.worker = worker;
        this.render = render;
        picker = activity.registerForActivityResult(
                new ActivityResultContracts.OpenDocument(), uri -> {
                    if (uri == null) { show("Import cancelled."); return; }
                    worker.execute(() -> {
                        try {
                            String code = RequestImage.read(activity.getApplicationContext(), uri);
                            activity.runOnUiThread(() -> importRequest.accept(code));
                        } catch (Exception error) {
                            activity.runOnUiThread(() -> show("Could not read a request. Select the original QR image or scan it."));
                        }
                    });
                });
        saveCertificate = activity.registerForActivityResult(
                new ActivityResultContracts.CreateDocument("application/pkix-cert"), uri -> {
                    if (uri == null) return;
                    worker.execute(() -> {
                        try {
                            RequestFiles.exportCertificate(activity, uri);
                        } catch (Exception error) {
                            activity.runOnUiThread(() -> show("Could not save the certificate. Choose another location."));
                            return;
                        }
                        activity.runOnUiThread(() -> show("Public certificate saved."));
                    });
                });
        scanner = activity.registerForActivityResult(
                new ScanContract(), result -> {
                    if (result.getContents() == null) show("Scan cancelled or camera unavailable. You can import a saved image.");
                    else importRequest.accept(result.getContents());
                });
    }

    public void scan() {
        scanner.launch(new ScanOptions().setDesiredBarcodeFormats(ScanOptions.QR_CODE)
                .setPrompt("Scan a Newhaven access request").setBeepEnabled(false).setOrientationLocked(false));
    }

    public void pickImage() { picker.launch(new String[]{"image/*"}); }
    public void exportCertificate() { saveCertificate.launch("phone.cer"); }
    public void clearImage() { image = null; }

    public void requestCode(NewhavenViews ui, Supplier<GateAccess.Phone> identity, BooleanSupplier foreground) {
        ui.title("Request code");
        if (image == null) {
            generate(identity);
            return;
        }
        ImageView code = new ImageView(ui.getContext());
        code.setImageBitmap(Bitmap.createBitmap(image, 0, 0, image.getWidth(), image.getWidth()));
        code.setAdjustViewBounds(true);
        code.setMaxWidth(ui.dp(340));
        code.setContentDescription("Newhaven request QR code");
        ui.add(code, 16);
        LinearLayout.LayoutParams p = (LinearLayout.LayoutParams) code.getLayoutParams();
        p.width = -2;
        p.gravity = Gravity.CENTER_HORIZONTAL;
        ui.requestId(identity.get().phoneId());
        ui.primary("Share request", nh_share, () -> share(identity.get().phoneId(), foreground));
    }

    private void generate(Supplier<GateAccess.Phone> identity) {
        GateAccess.Phone current = identity.get();
        worker.execute(() -> {
            try {
                Bitmap bitmap = RequestImage.render(current.request(), current.phoneId());
                activity.runOnUiThread(() -> {
                    if (session.page() == Page.REQUEST && current == identity.get()) { image = bitmap; render.run(); }
                });
            } catch (Exception error) {
                activity.runOnUiThread(() -> {
                    if (session.page() == Page.REQUEST && current == identity.get()) {
                        session.navigate(Page.HOME);
                        show("Could not create the request image.");
                    }
                });
            }
        });
    }

    private void share(byte[] phoneId, BooleanSupplier foreground) {
        Bitmap current = image;
        String id = requestID(phoneId);
        worker.execute(() -> {
            try {
                var uri = RequestFiles.share(activity.getApplicationContext(), current, id);
                activity.runOnUiThread(() -> {
                    if (!foreground.getAsBoolean()) return;
                    activity.startActivity(RequestFiles.chooser(uri));
                });
            } catch (Exception error) {
                activity.runOnUiThread(() -> show("Could not share this request. Try again."));
            }
        });
    }

    private void show(String message) {
        session.show(message);
        render.run();
    }
}
