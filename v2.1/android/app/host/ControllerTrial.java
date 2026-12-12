package com.newhaven.gate;

import static com.newhaven.gate.AccessProtocol.*;

import java.io.EOFException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.security.KeyStore;
import java.security.PrivateKey;
import java.security.cert.CertificateExpiredException;
import java.security.cert.CertificateFactory;
import java.security.cert.X509Certificate;
import java.util.Arrays;
import java.util.UUID;
import java.util.concurrent.TimeUnit;
import javax.net.ssl.SSLHandshakeException;

// Desktop test only. Each exchange starts a new instance of the real controller
// so enrollment and removal depend on persisted state across process restarts.
public final class ControllerTrial {
    private static final Path TRUST = Path.of(".gate-local/v2/public");
    private final X509Certificate gate = certificate(TRUST.resolve("gate.der"));
    private final X509Certificate root = certificate(TRUST.resolve("root.der"));
    private final String hostname = Files.readString(TRUST.resolve("server-name.txt")).trim();
    private final byte[] gateId = fingerprint(gate.getPublicKey());

    private ControllerTrial() throws Exception {}

    private static X509Certificate certificate(Path path) throws Exception {
        try (var file = Files.newInputStream(path)) {
            return (X509Certificate) CertificateFactory.getInstance("X.509").generateCertificate(file);
        }
    }

    private static void check(boolean condition, String message) {
        if (!condition) throw new AssertionError(message);
    }

    private Reply exchange(String client, Request request, boolean provision, boolean expectDenial) throws Exception {
        KeyStore store = KeyStore.getInstance("PKCS12");
        char[] password = "fixture".toCharArray();
        try (var file = Files.newInputStream(Path.of(client + ".p12"))) { store.load(file, password); }
        String alias = store.aliases().nextElement();
        AccessTLS tls = new AccessTLS((PrivateKey) store.getKey(alias, password),
                (X509Certificate) store.getCertificate(alias), root, gate, hostname, request);
        ProcessBuilder command = new ProcessBuilder("./controller");
        if (provision) command.command().add("owner.cer");
        Path log = Files.createTempFile("d5-host-controller-", ".log");
        Process server = command.redirectError(log.toFile()).start();
        boolean refused = false;
        try {
            byte[] input = new byte[0];
            while (tls.receipt() == null) {
                byte[] output = tls.receive(input);
                if (output.length > 0) {
                    server.getOutputStream().write(output);
                    server.getOutputStream().flush();
                }
                if (tls.receipt() != null) break;
                byte[] fragment = new byte[18];
                int count = server.getInputStream().read(fragment);
                if (count < 0) throw new EOFException("Controller disconnected");
                input = Arrays.copyOf(fragment, count);
            }
            Reply receipt = tls.receipt();
            if (expectDenial) check(receipt.result() == DENIED || receipt.result() == REVOKED, "Expected denial");
            else check(receipt.result() == OK, "Operation " + request.operation() + " failed with " + receipt.result());
            return receipt;
        } catch (EOFException | SSLHandshakeException error) {
            if (!expectDenial || tls.established()) throw error;
            refused = true;
            return null;
        } finally {
            try {
                server.getOutputStream().close();
                if (!server.waitFor(5, TimeUnit.SECONDS)) throw new AssertionError("Controller did not close after EOF");
                String evidence = Files.readString(log);
                System.err.print(evidence);
                if (refused) {
                    check(server.exitValue() == 1 && (evidence.contains("Handshake rejected") ||
                            evidence.contains("Wrong client")), "No controller evidence for denial");
                } else check(server.exitValue() == 0, "Controller failed");
            } finally {
                if (server.isAlive()) server.destroyForcibly();
                Files.deleteIfExists(log);
            }
        }
    }

    private Reply roster() throws Exception {
        return exchange("owner", list(UUID.randomUUID(), gateId, 0, 0), false, false);
    }

    private Enrollment request() throws Exception {
        return parseQR(Files.readString(Path.of("request.txt")), gateId);
    }

    private void run(String step) throws Exception {
        switch (step) {
            case "share" -> Files.writeString(Path.of("request.txt"), qr(gateId, Files.readAllBytes(Path.of("tenant.cer"))));
            case "rejectExpiredRequest" -> {
                try {
                    request();
                    throw new AssertionError("Expired phone request accepted");
                } catch (IllegalArgumentException rejection) {
                    if (!(rejection.getCause() instanceof CertificateExpiredException)) throw rejection;
                }
            }
            case "grant" -> {
                Reply owner = exchange("owner", status(UUID.randomUUID(), gateId), !Files.exists(Path.of("state")), false);
                check(owner.role() == OWNER, "Provisioned phone did not become owner");
                Enrollment tenant = request();
                exchange("owner", grant(UUID.randomUUID(), gateId, owner.revision(), tenant, "Alice", "2B"), false, false);
                Reply roster = roster();
                check(roster.next() == END && roster.devices().size() == 1, "Expected one enrolled phone");
                Device device = roster.devices().get(0);
                check(device.enabled() && Arrays.equals(tenant.id(), device.id()) && "Alice".equals(device.label()) && "2B".equals(device.unit()),
                        "Saved grant differs from the reviewed request");
            }
            case "legacyOn", "legacyOff" -> {
                boolean enabled = step.equals("legacyOn");
                Reply before = roster();
                check(before.legacyAvailable(), "Owner switch unavailable");
                Request change = setLegacy(UUID.randomUUID(), gateId, before.revision(), enabled);
                Reply saved = exchange("owner", change, false, false);
                long expected = before.revision() + (before.grace() == enabled ? 0 : 1);
                check(saved.revision() == expected, "Unexpected legacy revision");
                Reply duplicate = exchange("owner", change, false, false);
                check(duplicate.revision() == expected, "Duplicate legacy mutation");
                Reply unchanged = exchange("owner", setLegacy(UUID.randomUUID(), gateId, expected, enabled), false, false);
                check(unchanged.revision() == expected, "Legacy no-op changed revision");
                Reply after = roster();
                check(after.legacyAvailable() && after.grace() == enabled && after.revision() == expected,
                        "Legacy readback mismatch");
            }
            case "legacyDenied" -> {
                Reply before = exchange("tenant", status(UUID.randomUUID(), gateId), false, false);
                check(!before.legacyAvailable(), "Tenant received owner capability");
                Reply denied = exchange("tenant", setLegacy(UUID.randomUUID(), gateId,
                        before.revision(), !before.grace()), false, true);
                check(denied != null && denied.result() == DENIED && !denied.legacyAvailable(),
                        "Expected authenticated legacy denial");
                Reply after = exchange("tenant", status(UUID.randomUUID(), gateId), false, false);
                check(after.grace() == before.grace() && after.revision() == before.revision(),
                        "Tenant changed legacy state");
            }
            case "disable", "enable" -> {
                boolean enabled = step.equals("enable");
                Reply before = roster();
                Device prior = before.devices().get(0);
                check(prior.enabled() != enabled && Arrays.equals(prior.id(), request().id()), "Unexpected starting grant");
                Reply changed = exchange("owner", setEnabled(UUID.randomUUID(), gateId, before.revision(),
                        prior.id(), enabled), false, false);
                Reply after = roster();
                Device current = after.devices().get(0);
                check(after.devices().size() == 1 && current.enabled() == enabled &&
                        Arrays.equals(prior.id(), current.id()) && current.generation() == changed.revision() &&
                        current.generation() > prior.generation(), "Incorrect saved tenant state");
            }
            case "disabled" -> {
                Reply state = exchange("tenant", status(UUID.randomUUID(), gateId), false, false);
                check(state.role() == DISABLED && state.token() == 0, "Expected disabled status");
                check(exchange("tenant", ped(UUID.randomUUID(), gateId, 0x200000001L), false, true) != null,
                        "Expected authenticated PED denial");
                check(exchange("tenant", list(UUID.randomUUID(), gateId, 0, 0), false, true) != null,
                        "Expected authenticated management denial");
            }
            case "ped" -> {
                Reply state = exchange("tenant", status(UUID.randomUUID(), gateId), false, false);
                check(state.role() == TENANT, "Unexpected status role");
                Reply reply = exchange("tenant", ped(UUID.randomUUID(), gateId, state.token()), false, false);
                check(reply.role() == TENANT, "Unexpected tenant role");
            }
            case "revoke" -> {
                exchange("owner", delete(UUID.randomUUID(), gateId, roster().revision(), request().id()), false, false);
                Reply removed = roster();
                check(removed.next() == END && removed.devices().isEmpty(), "Revoked phone remains listed");
            }
            case "deny" -> exchange("tenant", status(UUID.randomUUID(), gateId), false, true);
            default -> throw new IllegalArgumentException("Unknown step");
        }
    }

    public static void main(String[] args) throws Exception { new ControllerTrial().run(args[0]); }
}
