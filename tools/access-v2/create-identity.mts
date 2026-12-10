// Create a local development gate identity once. Only public/ belongs in phone builds.
import { execFileSync } from "node:child_process";
import { createHash, X509Certificate } from "node:crypto";
import { existsSync, mkdirSync, mkdtempSync, readFileSync, renameSync, rmSync, writeFileSync } from "node:fs";
import { join, resolve } from "node:path";

process.umask(0o077);
const parent = resolve(".gate-local");
const target = join(parent, "v2");
if (existsSync(target)) throw new Error("Identity already exists. Preserve it and its public pin.");
mkdirSync(parent, { recursive: true });
const work = mkdtempSync(join(parent, "identity-"));
const server = "gate.local";
function openssl(...args: string[]) {
  return execFileSync("openssl", args, { cwd: work });
}
try {
  mkdirSync(join(work, "public"));
  for (const name of ["root", "gate"]) {
    openssl("genpkey", "-algorithm", "EC", "-pkeyopt", "ec_paramgen_curve:P-256", "-out", name + ".key");
  }
  openssl("req", "-new", "-x509", "-key", "root.key", "-days", "365", "-subj", "/CN=D5 development CA",
    "-addext", "basicConstraints=critical,CA:TRUE", "-addext", "keyUsage=critical,keyCertSign", "-out", "root.pem");
  openssl("req", "-new", "-key", "gate.key", "-subj", "/CN=" + server, "-out", "gate.csr");
  writeFileSync(join(work, "extensions"), [
    "basicConstraints=critical,CA:FALSE", "keyUsage=critical,digitalSignature",
    "extendedKeyUsage=serverAuth", "subjectAltName=DNS:" + server, "",
  ].join("\n"));
  openssl("x509", "-req", "-in", "gate.csr", "-CA", "root.pem", "-CAkey", "root.key",
    "-CAcreateserial", "-days", "90", "-extfile", "extensions", "-out", "gate.pem");
  const cert = new X509Certificate(readFileSync(join(work, "gate.pem")));
  const root = new X509Certificate(readFileSync(join(work, "root.pem")));
  const spki = cert.publicKey.export({ type: "spki", format: "der" });
  const pin = createHash("sha256").update(spki).digest("hex");
  writeFileSync(join(work, "public/root.der"), root.raw);
  writeFileSync(join(work, "public/gate.der"), cert.raw);
  writeFileSync(join(work, "public/server-name.txt"), server + "\n");
  writeFileSync(join(work, "public/pin.hex"), pin + "\n");
  const key = openssl("ec", "-in", "gate.key", "-outform", "DER");
  const array = (name: string, bytes: Buffer) =>
    "static const unsigned char " + name + "[] = {" + Array.from(bytes).join(",") + "};\n";
  writeFileSync(join(work, "gate_identity.h"), array("gateCert", cert.raw) + array("gateKey", key));
  renameSync(work, target);
  console.log("Development gate public key SHA-256", pin);
  console.log("Gate certificate expires", cert.validTo);
} catch (error) {
  rmSync(work, { recursive: true, force: true });
  throw error;
}
