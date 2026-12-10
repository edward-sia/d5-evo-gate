package com.newhaven.gate;

import java.io.*;
import java.nio.file.*;
import java.security.cert.*;
import java.time.Instant;
import java.util.*;
import javax.net.ssl.*;

public final class NativeTrust {
    private static X509Certificate cert(String name) throws Exception {
        try (InputStream input = Files.newInputStream(Path.of(name + ".der"))) {
            return (X509Certificate) CertificateFactory.getInstance("X.509").generateCertificate(input);
        }
    }

    private static X509TrustManager verifier(String anchor, String time) throws Exception {
        var root = cert(anchor);
        var pin = cert("original");
        if (time.equals("now")) return AccessTLS.gateTrust(root, pin, "gate.local");

        // Inject the date only into a desktop PKIX verifier. No app clock override.
        var params = new PKIXBuilderParameters(Set.of(new TrustAnchor(root, null)), null);
        params.setDate(Date.from(Instant.parse(time)));
        params.setRevocationEnabled(false); // Offline private CA with no revocation service.
        var factory = TrustManagerFactory.getInstance("PKIX");
        factory.init(new CertPathTrustManagerParameters(params));
        return AccessTLS.pinnedTrust((X509TrustManager) factory.getTrustManagers()[0], pin, "gate.local");
    }

    private static String reason(CertificateException rejection) throws CertificateException {
        if ("This is a different gate.".equals(rejection.getMessage())) return "identity";
        for (Throwable cause = rejection; cause != null; cause = cause.getCause()) {
            if (cause instanceof CertPathBuilderException) return "chain";
            if (cause instanceof CertPathValidatorException failure) {
                if (failure.getReason() == CertPathValidatorException.BasicReason.EXPIRED ||
                    failure.getReason() == CertPathValidatorException.BasicReason.NOT_YET_VALID) return "time";
            }
        }
        throw rejection;
    }

    public static void main(String[] args) throws Exception {
        for (String line : Files.readAllLines(Path.of("cases"))) {
            String[] fields = line.split(" ");
            var manager = verifier(fields[0], fields[2]);
            var chain = new X509Certificate[]{cert(fields[1])};
            try {
                manager.checkServerTrusted(chain, "ECDHE_ECDSA");
                System.out.println("accept");
            } catch (CertificateException rejected) {
                System.out.println(reason(rejected));
            }
        }
    }
}
