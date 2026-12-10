package com.newhaven.bench;

import java.nio.file.Files;
import java.nio.file.Path;
import java.security.KeyStore;
import java.security.PrivateKey;
import java.security.cert.CertificateFactory;
import java.security.cert.X509Certificate;
import java.util.Arrays;

// Desktop adapter for the same SSLEngine loop used with Android Keystore.
public final class JavaProbe {
    private static X509Certificate read(String name) throws Exception {
        try (var stream = Files.newInputStream(Path.of(".local/public", name))) {
            return (X509Certificate) CertificateFactory.getInstance("X.509").generateCertificate(stream);
        }
    }

    public static void main(String[] args) throws Exception {
        char[] password = "fixture".toCharArray();
        KeyStore store = KeyStore.getInstance("PKCS12");
        try (var stream = Files.newInputStream(Path.of(args[0]))) { store.load(stream, password); }
        String alias = store.aliases().nextElement();
        ProbeTLS tls = new ProbeTLS((PrivateKey) store.getKey(alias, password),
                (X509Certificate) store.getCertificate(alias), read("root.der"), read("gate.der"),
                Arrays.asList(args).contains("--wrong-pin"));
        Process server = new ProcessBuilder(".local/host").redirectError(ProcessBuilder.Redirect.INHERIT).start();
        try {
            byte[] incoming = new byte[0];
            while (!tls.acknowledged()) {
                server.getOutputStream().write(tls.receive(incoming));
                server.getOutputStream().flush();
                if (tls.acknowledged()) break;
                byte[] fragment = new byte[18];
                int count = server.getInputStream().read(fragment);
                if (count < 0) throw new IllegalStateException("Server disconnected");
                incoming = Arrays.copyOf(fragment, count);
            }
            System.out.println("Java TLS acknowledged");
        } finally { server.destroy(); }
    }
}
