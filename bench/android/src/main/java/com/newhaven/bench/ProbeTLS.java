package com.newhaven.bench;

import java.io.ByteArrayOutputStream;
import java.net.Socket;
import java.nio.ByteBuffer;
import java.security.KeyStore;
import java.security.MessageDigest;
import java.security.Principal;
import java.security.PrivateKey;
import java.security.cert.CertificateException;
import java.security.cert.X509Certificate;
import javax.net.ssl.*;

// One engine and one trust decision per BLE connection. Only the public
// certificate and a signing handle are needed from the device key provider.
final class ProbeTLS {
    private final SSLEngine engine;
    private final ByteBuffer incoming = ByteBuffer.allocate(32768);
    private final ByteBuffer outgoing = ByteBuffer.allocate(32768);
    private final ByteBuffer plain = ByteBuffer.allocate(16384);
    private final ByteBuffer probe = ByteBuffer.wrap(new byte[]{'P'});
    private boolean established;
    private boolean acknowledged;

    ProbeTLS(PrivateKey key, X509Certificate phone, X509Certificate root,
             X509Certificate gate, boolean wrongPin) throws Exception {
        KeyStore anchors = KeyStore.getInstance(KeyStore.getDefaultType());
        anchors.load(null, null);
        anchors.setCertificateEntry("bench", root);
        TrustManagerFactory factory = TrustManagerFactory.getInstance(TrustManagerFactory.getDefaultAlgorithm());
        factory.init(anchors);
        X509TrustManager verifier = (X509TrustManager) factory.getTrustManagers()[0];
        byte[] expected = (wrongPin ? root : gate).getPublicKey().getEncoded();
        X509TrustManager pinned = new X509TrustManager() {
            public X509Certificate[] getAcceptedIssuers() { return verifier.getAcceptedIssuers(); }
            public void checkClientTrusted(X509Certificate[] chain, String type) throws CertificateException {
                throw new CertificateException("Client only");
            }
            public void checkServerTrusted(X509Certificate[] chain, String type) throws CertificateException {
                verifier.checkServerTrusted(chain, type);
                if (!MessageDigest.isEqual(expected, chain[0].getPublicKey().getEncoded()))
                    throw new CertificateException("Wrong gate pin");
                boolean named = false;
                var names = chain[0].getSubjectAlternativeNames();
                if (names != null) {
                    for (var name : names)
                        if (Integer.valueOf(2).equals(name.get(0)) && "bench-gate".equals(name.get(1))) named = true;
                }
                if (!named) throw new CertificateException("Wrong gate name");
            }
        };
        SSLContext context = SSLContext.getInstance("TLS");
        context.init(new KeyManager[]{new DeviceKey(key, phone)}, new TrustManager[]{pinned}, null);
        engine = context.createSSLEngine("bench-gate", 443);
        engine.setUseClientMode(true);
        engine.setEnabledProtocols(new String[]{"TLSv1.2"});
        engine.setEnabledCipherSuites(new String[]{"TLS_ECDHE_ECDSA_WITH_AES_128_GCM_SHA256"});
        engine.beginHandshake();
    }

    boolean established() { return established; }
    boolean acknowledged() { return acknowledged; }

    byte[] receive(byte[] bytes) throws Exception {
        if (acknowledged || bytes.length > incoming.remaining()) throw new SSLException("Invalid TLS input");
        incoming.put(bytes);
        ByteArrayOutputStream result = new ByteArrayOutputStream();
        while (!acknowledged) {
            SSLEngineResult step;
            switch (engine.getHandshakeStatus()) {
                case NEED_TASK:
                    Runnable task;
                    while ((task = engine.getDelegatedTask()) != null) task.run();
                    continue;
                case NEED_WRAP:
                    step = wrap(ByteBuffer.allocate(0), result);
                    break;
                case NOT_HANDSHAKING:
                    if (!established) throw new SSLException("Incomplete authentication");
                    if (probe.hasRemaining()) {
                        step = wrap(probe, result);
                        break;
                    }
                    // The next application record must be the one-byte reply.
                    // fall through
                case NEED_UNWRAP:
                    incoming.flip();
                    step = engine.unwrap(incoming, plain);
                    incoming.compact();
                    if (step.getStatus() == SSLEngineResult.Status.BUFFER_UNDERFLOW) return result.toByteArray();
                    if (plain.position() > 0) {
                        if (!established || probe.hasRemaining() || plain.position() != 1 || plain.get(0) != 'A')
                            throw new SSLException("Invalid acknowledgement");
                        acknowledged = true;
                    }
                    break;
                default: throw new SSLException("Unexpected TLS state");
            }
            if (step.getStatus() != SSLEngineResult.Status.OK) throw new SSLException("TLS " + step.getStatus());
            if (step.getHandshakeStatus() == SSLEngineResult.HandshakeStatus.FINISHED) established = true;
            if (step.bytesConsumed() == 0 && step.bytesProduced() == 0) {
                switch (step.getHandshakeStatus()) {
                    case NEED_UNWRAP:
                    case NOT_HANDSHAKING:
                        return result.toByteArray();
                    case NEED_WRAP:
                        throw new SSLException("TLS writer made no progress");
                    default:
                        break;
                }
            }
        }
        return result.toByteArray();
    }

    private SSLEngineResult wrap(ByteBuffer source, ByteArrayOutputStream result) throws SSLException {
        outgoing.clear();
        SSLEngineResult step = engine.wrap(source, outgoing);
        if (result.size() + outgoing.position() > 8192) throw new SSLException("TLS output limit");
        result.write(outgoing.array(), 0, outgoing.position());
        return step;
    }

    private static final class DeviceKey extends X509ExtendedKeyManager {
        private final PrivateKey key;
        private final X509Certificate certificate;
        DeviceKey(PrivateKey key, X509Certificate certificate) { this.key = key; this.certificate = certificate; }
        public String[] getClientAliases(String type, Principal[] issuers) {
            return "EC".equals(type) ? new String[]{"phone"} : null;
        }
        public String chooseClientAlias(String[] types, Principal[] issuers, Socket socket) {
            if (types != null) for (String type : types) if ("EC".equals(type)) return "phone";
            return null;
        }
        public String chooseEngineClientAlias(String[] types, Principal[] issuers, SSLEngine engine) {
            return chooseClientAlias(types, issuers, null);
        }
        public X509Certificate[] getCertificateChain(String alias) {
            return "phone".equals(alias) ? new X509Certificate[]{certificate} : null;
        }
        public PrivateKey getPrivateKey(String alias) { return "phone".equals(alias) ? key : null; }
        public String[] getServerAliases(String type, Principal[] issuers) { return null; }
        public String chooseServerAlias(String type, Principal[] issuers, Socket socket) { return null; }
    }
}
