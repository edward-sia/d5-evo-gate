package com.newhaven.gate;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.net.Uri;
import androidx.core.content.FileProvider;
import com.google.zxing.BarcodeFormat;
import com.google.zxing.BinaryBitmap;
import com.google.zxing.DecodeHintType;
import com.google.zxing.EncodeHintType;
import com.google.zxing.RGBLuminanceSource;
import com.google.zxing.common.BitMatrix;
import com.google.zxing.common.HybridBinarizer;
import com.google.zxing.qrcode.QRCodeReader;
import com.google.zxing.qrcode.QRCodeWriter;
import com.google.zxing.qrcode.decoder.ErrorCorrectionLevel;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.util.Collections;

final class RequestImage {
    static BitMatrix encode(String text) throws Exception {
        return new QRCodeWriter().encode(text, BarcodeFormat.QR_CODE, 1024, 1024,
                Collections.singletonMap(EncodeHintType.ERROR_CORRECTION, ErrorCorrectionLevel.M));
    }

    static String decode(int width, int height, int[] pixels) throws Exception {
        var source = new RGBLuminanceSource(width, height, pixels);
        var image = new BinaryBitmap(new HybridBinarizer(source));
        return new QRCodeReader().decode(image, Collections.singletonMap(DecodeHintType.TRY_HARDER, true)).getText();
    }

    static Bitmap render(DeviceIdentity identity) throws Exception {
        BitMatrix matrix = encode(identity.request);
        Bitmap bitmap = Bitmap.createBitmap(1024, 1136, Bitmap.Config.ARGB_8888);
        Canvas canvas = new Canvas(bitmap);
        canvas.drawColor(Color.WHITE);
        int[] row = new int[1024];
        for (int y = 0; y < 1024; y++) {
            for (int x = 0; x < row.length; x++) row[x] = matrix.get(x, y) ? Color.BLACK : Color.WHITE;
            bitmap.setPixels(row, 0, row.length, 0, y, row.length, 1);
        }
        Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
        paint.setColor(Color.BLACK);
        paint.setTextAlign(Paint.Align.CENTER);
        paint.setTextSize(42);
        canvas.drawText("Newhaven   /   Request " + AccessProtocol.requestID(identity.phoneId), 512, 1072, paint);
        return bitmap;
    }

    static Uri share(Context context, Bitmap image, String requestId) throws IOException {
        File dir = new File(context.getCacheDir(), "public-requests");
        if (!dir.isDirectory() && !dir.mkdirs()) throw new IOException("Cannot create request directory.");
        File output = new File(dir, "newhaven-" + requestId + ".png");
        try (FileOutputStream file = new FileOutputStream(output)) {
            if (!image.compress(Bitmap.CompressFormat.PNG, 100, file)) throw new IOException("Cannot save request.");
        }
        return FileProvider.getUriForFile(context, context.getPackageName() + ".requests", output);
    }

    static String read(Context context, Uri uri) throws Exception {
        if (!"content".equals(uri.getScheme())) throw new IOException("Choose a saved image.");
        // Inspect and decode the same bounded bytes, even if the provider changes.
        byte[] bytes;
        try (var stream = context.getContentResolver().openInputStream(uri)) {
            if (stream == null) throw new IOException("Cannot open this image.");
            ByteArrayOutputStream data = new ByteArrayOutputStream();
            byte[] buffer = new byte[16384];
            int count;
            while ((count = stream.read(buffer)) != -1) {
                if (data.size() + count > 12 * 1024 * 1024) throw new IOException("Image exceeds 12 MiB.");
                data.write(buffer, 0, count);
            }
            bytes = data.toByteArray();
        }
        BitmapFactory.Options options = new BitmapFactory.Options();
        options.inJustDecodeBounds = true;
        BitmapFactory.decodeByteArray(bytes, 0, bytes.length, options);
        int longest = Math.max(options.outHeight, options.outWidth);
        if (longest < 1 || longest > 32768) throw new IOException("Unsupported image dimensions.");
        options.inSampleSize = 1;
        while (longest / options.inSampleSize > 2048) options.inSampleSize *= 2;
        options.inJustDecodeBounds = false;
        Bitmap image = BitmapFactory.decodeByteArray(bytes, 0, bytes.length, options);
        if (image == null) throw new IOException("Cannot read this image.");
        try {
            int w = image.getWidth(), h = image.getHeight();
            if (w > 2049 || h > 2049) throw new IOException("Image too large.");
            int[] pixels = new int[w * h];
            image.getPixels(pixels, 0, w, 0, 0, w, h);
            return decode(w, h, pixels);
        } finally { image.recycle(); }
    }

    private RequestImage() {}
}
