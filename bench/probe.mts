import { spawn } from "node:child_process";
import { X509Certificate, createHash } from "node:crypto";
import { readFileSync } from "node:fs";
import { Duplex } from "node:stream";
import tls from "node:tls";
import { fileURLToPath } from "node:url";

process.chdir(fileURLToPath(new URL(".", import.meta.url)));
const mode = process.argv[2] ?? "match";
if (!["match", "other-client", "wrong-pin"].includes(mode)) throw new Error("Unknown bench case");
const transport = process.argv[3] ?? "bluetooth";
if (!["bluetooth", "host"].includes(transport)) throw new Error("Unknown bench transport");
const client = mode === "other-client" ? "other" : "client";
const read = (name: string) => readFileSync(".local/" + name);
function pin(cert: X509Certificate) {
  return createHash("sha256").update(cert.publicKey.export({ format: "der", type: "spki" })).digest("hex");
}
const expected = pin(new X509Certificate(read(mode === "wrong-pin" ? "other.pem" : "bench-gate.pem")));
const credentials = { ca: read("ca.pem"), cert: read(client + ".pem"), key: read(client + ".key") };
const started = performance.now();
const bridge = spawn(transport === "host" ? ".local/host" : ".local/bridge", [], {
  stdio: ["pipe", "pipe", "inherit"],
});
const wire = Duplex.from({ readable: bridge.stdout, writable: bridge.stdin });
bridge.on("error", error => wire.destroy(error));
const secure = tls.connect({
  ...credentials, socket: wire, servername: "bench-gate", rejectUnauthorized: true,
  minVersion: "TLSv1.2", maxVersion: "TLSv1.2",
  ciphers: "ECDHE-ECDSA-AES128-GCM-SHA256", ecdhCurve: "prime256v1",
  checkServerIdentity(host, cert) {
    const error = tls.checkServerIdentity(host, cert);
    if (error) return error;
    if (pin(new X509Certificate(cert.raw)) !== expected) return new Error("Wrong gate pin");
  },
});
let finished = false;
const timeout = setTimeout(() => finish(false, "Timed out waiting for the bench"), 100000);
function finish(success: boolean, message: string) {
  if (finished) return;
  finished = true;
  clearTimeout(timeout);
  console.error(message);
  process.exitCode = success ? 0 : 1;
  secure.destroy();
  wire.destroy();
  bridge.kill();
}
secure.on("error", error => finish(false, error.message));
secure.on("close", () => finish(false, "Connection closed without an acknowledgement"));
secure.once("secureConnect", () => {
  if (!secure.authorized || secure.isSessionReused()) return finish(false, "Expected fresh mutual TLS");
  console.error("Fresh TLS established in " + Math.round(performance.now() - started) + " ms");
  secure.write("P");
});
secure.once("data", data => {
  if (!data.equals(Buffer.from("A"))) return finish(false, "Unexpected response");
  if (mode !== "match") return finish(false, "ERROR: negative case received an acknowledgement");
  finish(true, transport + " authenticated and acknowledged in " + Math.round(performance.now() - started) + " ms");
});
