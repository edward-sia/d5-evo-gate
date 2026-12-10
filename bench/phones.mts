// Export only public trust material for the phone apps. The optional arguments
// replace the entire phone list for the separate transport-phones build.
import { createHash, X509Certificate } from "node:crypto";
import { mkdirSync, readFileSync, renameSync, writeFileSync } from "node:fs";
import { fileURLToPath } from "node:url";
import { join, resolve } from "node:path";

const directory = fileURLToPath(new URL(".local/", import.meta.url));
const files = process.argv.slice(2).map(file => resolve(file));
if (files.length > 2) throw new Error("Supply at most two public phone certificates");
const read = (name: string) => new X509Certificate(readFileSync(join(directory, name)));
const ca = read("ca.pem");
const gate = read("bench-gate.pem");
function fingerprint(cert: X509Certificate) {
  const key = cert.publicKey.export({ type: "spki", format: "der" });
  return createHash("sha256").update(key).digest("hex");
}
function current(cert: X509Certificate) {
  return Date.parse(cert.validFrom) <= Date.now() && Date.now() < Date.parse(cert.validTo);
}
if (!current(gate) || !current(ca) || !gate.verify(ca.publicKey) || !gate.checkHost("bench-gate"))
  throw new Error("Invalid or expired local bench identity");
const phones = files.map(file => {
  const bytes = readFileSync(file);
  if (bytes.length > 4096 || bytes.includes("PRIVATE KEY")) throw new Error("Expected one public certificate");
  const cert = new X509Certificate(bytes);
  if (cert.raw.length > 1536 || cert.ca || !current(cert) || cert.subject !== cert.issuer ||
      cert.publicKey.asymmetricKeyDetails?.namedCurve !== "prime256v1" || !cert.verify(cert.publicKey))
    throw new Error("Expected a current, self-signed P-256 phone leaf");
  return cert;
});
if (new Set(phones.map(fingerprint)).size !== phones.length) throw new Error("Duplicate phone key");
const output = join(directory, "public");
mkdirSync(output, { recursive: true });
writeFileSync(join(output, "root.der"), ca.raw);
writeFileSync(join(output, "gate.der"), gate.raw);
console.log("Gate public key SHA-256", fingerprint(gate));
if (phones.length) {
  const declarations = phones.map((cert, index) => {
    console.log("Phone public key SHA-256", fingerprint(cert));
    return "static const unsigned char phone" + index + "[] = {" + Array.from(cert.raw).join(",") + "};";
  });
  declarations.push("static const PhoneLeaf phones[] = {");
  phones.forEach((_, i) => declarations.push("  {phone" + i + ", sizeof(phone" + i + ")},"));
  declarations.push("};", "");
  const header = join(directory, "phones.h");
  writeFileSync(header + ".tmp", declarations.join("\n"));
  renameSync(header + ".tmp", header);
} else {
  console.log("Exported public app resources. Existing phone selections are unchanged.");
}
