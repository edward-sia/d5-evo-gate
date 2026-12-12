package com.newhaven.gate.feature.enrollment.data;

import android.content.ClipData;
import android.content.Context;
import android.content.Intent;
import android.graphics.Bitmap;
import android.net.Uri;
import androidx.core.content.FileProvider;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;

public final class RequestFiles {
    public static Uri share(Context context, Bitmap image, String requestId) throws IOException {
        File dir = new File(context.getCacheDir(), "public-requests");
        if (!dir.isDirectory() && !dir.mkdirs()) throw new IOException("Cannot create request directory.");
        File output = new File(dir, "newhaven-" + requestId + ".png");
        try (FileOutputStream file = new FileOutputStream(output)) {
            if (!image.compress(Bitmap.CompressFormat.PNG, 100, file)) throw new IOException("Cannot save request.");
        }
        return FileProvider.getUriForFile(context, context.getPackageName() + ".requests", output);
    }

    public static Intent chooser(Uri uri) {
        Intent send = new Intent(Intent.ACTION_SEND).setType("image/png")
                .putExtra(Intent.EXTRA_STREAM, uri).addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
        send.setClipData(ClipData.newRawUri("Newhaven request", uri));
        return Intent.createChooser(send, "Share request");
    }

    public static void exportCertificate(Context context, Uri uri) throws IOException {
        try (var source = context.openFileInput("phone.cer");
             var destination = context.getContentResolver().openOutputStream(uri, "wt")) {
            if (destination == null) throw new java.io.IOException("No file destination");
            byte[] buffer = new byte[1024];
            int count;
            while ((count = source.read(buffer)) != -1) destination.write(buffer, 0, count);
        }
    }

    private RequestFiles() {}
}
