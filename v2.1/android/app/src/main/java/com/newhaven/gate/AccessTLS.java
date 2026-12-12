package com.newhaven.gate;

import java.io.ByteArrayOutputStream;
import java.nio.ByteBuffer;
import java.security.PrivateKey;
import java.security.cert.X509Certificate;
import javax.net.ssl.*;

final class AccessTLS {
    private final SSLEngine engine;
    private final ByteBuffer incoming = ByteBuffer.allocate(32768);
    private final ByteBuffer outgoing = ByteBuffer.allocate(32768);
    private final ByteBuffer plain = ByteBuffer.allocate(16384);
    private final AccessProtocol.Request request;
    private final ByteBuffer command;
    private final ReplyBuffer reply = new ReplyBuffer();
    private AccessProtocol.Reply receipt;
    private boolean established;

    AccessTLS(PrivateKey key, X509Certificate phone, X509Certificate root,
             X509Certificate gate, String hostname, AccessProtocol.Request request) throws Exception {
        this.request = request;
        command = ByteBuffer.wrap(request.bytes());
        X509TrustManager pinned = gateTrust(root, gate, hostname);
        SSLContext context = SSLContext.getInstance("TLS");
        context.init(new KeyManager[]{new DeviceKey(key, phone)}, new TrustManager[]{pinned}, null);
        engine = context.createSSLEngine(hostname, 443);
        engine.setUseClientMode(true);
        engine.setEnabledProtocols(new String[]{"TLSv1.2"});
        engine.setEnabledCipherSuites(new String[]{"TLS_ECDHE_ECDSA_WITH_AES_128_GCM_SHA256"});
        engine.beginHandshake();
    }

    static X509TrustManager gateTrust(X509Certificate root, X509Certificate gate, String hostname) throws Exception {
        return GateTrust.gateTrust(root, gate, hostname);
    }

    static X509TrustManager pinnedTrust(X509TrustManager verifier, X509Certificate gate, String hostname) {
        return GateTrust.pinnedTrust(verifier, gate, hostname);
    }

    boolean established() { return established; }
    boolean sent() { return command.position() != 0; }
    AccessProtocol.Reply receipt() { return receipt; }

    byte[] receive(byte[] bytes) throws Exception {
        if (receipt != null || bytes.length > incoming.remaining()) throw new SSLException("Invalid TLS input");
        incoming.put(bytes);
        ByteArrayOutputStream result = new ByteArrayOutputStream();
        while (receipt == null) {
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
                    if (command.hasRemaining()) {
                        step = wrap(command, result);
                        break;
                    }
                case NEED_UNWRAP:
                    incoming.flip();
                    step = engine.unwrap(incoming, plain);
                    incoming.compact();
                    if (step.getStatus() == SSLEngineResult.Status.BUFFER_UNDERFLOW) return result.toByteArray();
                    if (plain.position() > 0) {
                        if (!established || command.hasRemaining()) throw new SSLException("Premature gate reply.");
                        receipt = reply.append(plain, request);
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
}
