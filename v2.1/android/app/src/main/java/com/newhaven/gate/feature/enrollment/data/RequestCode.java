package com.newhaven.gate.feature.enrollment.data;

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
import java.util.Collections;

final class RequestCode {
    static BitMatrix encode(String text) throws Exception {
        return new QRCodeWriter().encode(text, BarcodeFormat.QR_CODE, 1024, 1024,
                Collections.singletonMap(EncodeHintType.ERROR_CORRECTION, ErrorCorrectionLevel.M));
    }

    static String decode(int width, int height, int[] pixels) throws Exception {
        var source = new RGBLuminanceSource(width, height, pixels);
        var image = new BinaryBitmap(new HybridBinarizer(source));
        return new QRCodeReader().decode(image, Collections.singletonMap(DecodeHintType.TRY_HARDER, true)).getText();
    }

    private RequestCode() {}
}
