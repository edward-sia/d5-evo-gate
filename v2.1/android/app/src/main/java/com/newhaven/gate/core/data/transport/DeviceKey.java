package com.newhaven.gate.core.data.transport;

import java.net.Socket;
import java.security.Principal;
import java.security.PrivateKey;
import java.security.cert.X509Certificate;
import javax.net.ssl.*;

final class DeviceKey extends X509ExtendedKeyManager {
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
