import assert from "node:assert/strict";
import { execFileSync } from "node:child_process";
import { generateKeyPairSync, X509Certificate } from "node:crypto";
import { join, resolve } from "node:path";

export function issuePhone(dir: string) {
  const ios = resolve(import.meta.dirname, "../../ios/Newhaven/Core");
  execFileSync("swiftc", ["-module-cache-path", join(dir, "issuer-cache"),
    join(ios, "Identity/GateSecurityError.swift"), join(ios, "Domain/AccessError.swift"),
    join(ios, "Identity/CertificateKey.swift"), join(ios, "Identity/PhoneCertificate.swift"), join(import.meta.dirname, "IssueFixture.swift"), "-o", "issue"], {cwd: dir});
  const {privateKey, publicKey} = generateKeyPairSync("ec", {namedCurve: "prime256v1"});
  const {x, y, d} = privateKey.export({format: "jwk"});
  const input = Buffer.concat([Buffer.of(4), ...[x!, y!, d!].map(value => Buffer.from(value, "base64url"))]);
  const der = execFileSync("./issue", [], {cwd: dir, input});
  const phone = new X509Certificate(der);
  assert.ok(der.length <= 768 && der.equals(phone.raw));
  assert.ok(phone.publicKey.equals(publicKey) && phone.verify(publicKey));
  assert.equal(phone.subject, phone.issuer);
  assert.equal(phone.ca, false);
  return {der, key: privateKey.export({format: "pem", type: "pkcs8"})};
}
