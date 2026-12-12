package com.newhaven.gate.core.data.transport;

import java.security.KeyStore;
import java.security.MessageDigest;
import java.security.cert.CertificateException;
import java.security.cert.X509Certificate;
import javax.net.ssl.*;

final class GateTrust {
    static X509TrustManager gateTrust(X509Certificate root, X509Certificate gate, String hostname) throws Exception {
        KeyStore anchors = KeyStore.getInstance(KeyStore.getDefaultType());
        anchors.load(null, null);
        anchors.setCertificateEntry("gate-ca", root);
        TrustManagerFactory factory = TrustManagerFactory.getInstance(TrustManagerFactory.getDefaultAlgorithm());
        factory.init(anchors);
        X509TrustManager verifier = (X509TrustManager) factory.getTrustManagers()[0];
        return pinnedTrust(verifier, gate, hostname);
    }

    static X509TrustManager pinnedTrust(X509TrustManager verifier, X509Certificate gate, String hostname) {
        byte[] expected = gate.getPublicKey().getEncoded();
        return new X509TrustManager() {
            public X509Certificate[] getAcceptedIssuers() { return verifier.getAcceptedIssuers(); }
            public void checkClientTrusted(X509Certificate[] chain, String type) throws CertificateException {
                throw new CertificateException("Client only");
            }
            public void checkServerTrusted(X509Certificate[] chain, String type) throws CertificateException {
                verifier.checkServerTrusted(chain, type);
                if (!MessageDigest.isEqual(expected, chain[0].getPublicKey().getEncoded()))
                    throw new CertificateException("This is a different gate.");
                boolean named = false;
                var names = chain[0].getSubjectAlternativeNames();
                if (names != null) {
                    for (var name : names)
                        if (Integer.valueOf(2).equals(name.get(0)) && hostname.equalsIgnoreCase(String.valueOf(name.get(1)))) named = true;
                }
                if (!named) throw new CertificateException("This is a different gate.");
            }
        };
    }

    private GateTrust() {}
}
