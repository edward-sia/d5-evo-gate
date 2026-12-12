package com.newhaven.gate.feature.enrollment.data;

import static org.junit.Assert.assertEquals;

import com.newhaven.gate.core.protocol.WireFixture;
import org.junit.Test;

public class RequestCodeTest extends WireFixture {
    @Test public void savedRequestCanBeDecodedAtMessagingSize() throws Exception {
        String text = fixture.optString("requestQR");
        var matrix = RequestCode.encode(text);
        int width = 512;
        int[] pixels = new int[width * width];
        for (int y = 0; y < width; y++)
            for (int x = 0; x < width; x++)
                pixels[y * width + x] = matrix.get(x * 2, y * 2) ? 0xff000000 : 0xffffffff;
        assertEquals(text, RequestCode.decode(width, width, pixels));
    }
}
