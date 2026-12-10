// Synthetic host experiment. Each TLS record travels over an ordered in-memory
// stream whose writes are delivered in pieces of at most one 20-byte ATT value.
import assert from "node:assert/strict";
import { execFileSync } from "node:child_process";
import { X509Certificate, createHash } from "node:crypto";
import { once } from "node:events";
import { mkdtempSync, readFileSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { Duplex } from "node:stream";
import { after, test } from "node:test";
import tls from "node:tls";

const directory = mkdtempSync(join(tmpdir(), "gate-host-tls-"));
after(() => rmSync(directory, { recursive: true, force: true }));

function identity(name: string) {
  const keyFile = join(directory, name + ".key");
  const certFile = join(directory, name + ".pem");
  execFileSync("openssl", [
    "req", "-new", "-x509", "-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:P-256",
    "-noenc", "-days", "1", "-subj", "/CN=" + name, "-keyout", keyFile, "-out", certFile,
  ], { stdio: "ignore" });
  return { key: readFileSync(keyFile), cert: readFileSync(certFile) };
}

function fingerprint(cert: X509Certificate) {
  const der = cert.publicKey.export({ format: "der", type: "spki" });
  return createHash("sha256").update(der).digest("hex");
}

const gate = identity("bench-gate");
const phone = identity("bench-phone");
const otherPhone = identity("other-phone");
const gatePin = fingerprint(new X509Certificate(gate.cert));
const profile = {
  minVersion: "TLSv1.2", maxVersion: "TLSv1.2",
  ciphers: "ECDHE-ECDSA-AES128-GCM-SHA256", ecdhCurve: "prime256v1",
} as const;

function endpoint() {
  let peer: Duplex;
  let pieces = 0;
  const stream = new Duplex({
    read() {},
    write(chunk: Buffer, _encoding, done) {
      // Deliver one piece per event-loop turn. The next TLS write starts only
      // after the receiver has had a chance to consume every piece of this one.
      function deliver(offset: number) {
        if (stream.destroyed || peer.destroyed) return done();
        if (offset >= chunk.length) return done();
        peer.push(chunk.subarray(offset, offset + 20));
        pieces++;
        setImmediate(deliver, offset + 20);
      }
      deliver(0);
    },
    final(done) { peer.push(null); done(); },
  });
  return { stream, connect(other: Duplex) { peer = other; }, count: () => pieces };
}

async function exchange(
  pin: string, clientIdentity?: ReturnType<typeof identity>, onAccepted = () => {},
) {
  const outgoing = endpoint();
  const incoming = endpoint();
  outgoing.connect(incoming.stream);
  incoming.connect(outgoing.stream);
  const server = tls.createServer({
    ...profile, ...gate, ca: phone.cert, requestCert: true, rejectUnauthorized: true,
  });
  let accepted = false;
  let serverSocket: tls.TLSSocket | undefined;
  server.on("secureConnection", socket => {
    serverSocket = socket;
    socket.on("error", () => {});
    socket.once("data", message => {
      if (socket.authorized && message.equals(Buffer.from("probe"))) {
        accepted = true;
        onAccepted();
        socket.write("ack");
      }
    });
  });
  server.emit("connection", incoming.stream);
  const client = tls.connect({
    ...profile, socket: outgoing.stream, ca: gate.cert,
    ...clientIdentity,
    servername: "bench-gate", rejectUnauthorized: true,
    checkServerIdentity(_host, cert) {
      if (fingerprint(new X509Certificate(cert.raw)) !== pin) return new Error("Gate pin mismatch");
    },
  });
  // The simulated bearer has no OS socket to propagate a peer shutdown.
  // Capture the actual server-side TLS verification error in the test.
  server.once("tlsClientError", error => {
    if (!serverSocket) client.destroy(error);
  });
  const timeout = setTimeout(() => client.destroy(new Error("Experiment timed out")), 5000);
  try {
    await once(client, "secureConnect");
    const reply = once(client, "data");
    client.write("probe");
    assert.equal((await reply)[0].toString(), "ack");
    assert.equal(client.getProtocol(), "TLSv1.2");
    assert.equal(client.getCipher().standardName, "TLS_ECDHE_ECDSA_WITH_AES_128_GCM_SHA256");
    assert.ok(outgoing.count() > 1 && incoming.count() > 1);
    return accepted;
  } finally {
    clearTimeout(timeout);
    client.destroy();
    serverSocket?.destroy();
    outgoing.stream.destroy();
    incoming.stream.destroy();
    server.close();
  }
}

test("mutual TLS carries an application round trip in fragmented writes", async () => {
  assert.equal(await exchange(gatePin, phone), true);
});
test("a different pinned public key rejects the authenticated gate", async () => {
  await assert.rejects(exchange(fingerprint(new X509Certificate(phone.cert)), phone), /Gate pin mismatch/);
});
test("a phone without a client identity cannot complete the exchange", async () => {
  await assert.rejects(exchange(gatePin), /peer did not return a certificate|certificate required/i);
});
test("an unrelated phone certificate cannot complete the exchange", async () => {
  let receipts = 0;
  await assert.rejects(exchange(gatePin, otherPhone, () => { receipts++; }),
    /certificate|unknown ca|socket hang up/i);
  assert.equal(receipts, 0);
});
