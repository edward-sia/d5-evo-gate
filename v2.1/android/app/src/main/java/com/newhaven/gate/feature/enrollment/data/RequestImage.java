package com.newhaven.gate.feature.enrollment.data;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.net.Uri;
import com.google.zxing.common.BitMatrix;
import com.newhaven.gate.core.domain.Access;
import java.io.ByteArrayOutputStream;
import java.io.IOException;

public final class RequestImage {
    public static Bitmap render(String request, byte[] phoneId) throws Exception {
        BitMatrix matrix = RequestCode.encode(request);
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
        canvas.drawText("Newhaven   /   Request " + Access.requestID(phoneId), 512, 1072, paint);
        return bitmap;
    }

    public static String read(Context context, Uri uri) throws Exception {
        if (!"content".equals(uri.getScheme())) throw new IOException("Choose a saved image.");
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
            return RequestCode.decode(w, h, pixels);
        } finally { image.recycle(); }
    }

    private RequestImage() {}
}
