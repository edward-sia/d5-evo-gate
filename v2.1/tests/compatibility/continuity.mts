import assert from "node:assert/strict";
import { execFileSync } from "node:child_process";
import { createHash, X509Certificate } from "node:crypto";
import { existsSync, readFileSync, renameSync, rmSync } from "node:fs";
import { join } from "node:path";

type Client = (step: string) => void;

export function renewFixture(dir: string) {
  const current = join(dir, ".gate-local/v2");
  const pin = readFileSync(join(current, "public/pin.hex"), "utf8").trim();
  const issuer = createHash("sha256").update(readFileSync(join(current, "public/root.der"))).digest("hex");
  execFileSync(process.execPath, [join(import.meta.dirname, "../../tools/renew-gate.mts"),
    "--current", current, "--keys", current, "--pin", pin, "--issuer", issuer,
    "--days", "120", "--out", join(dir, "renewed")], {cwd: dir, stdio: "pipe"});
}

export function continuity(dir: string, android: Client, apple: Client) {
  const file = (name: string) => join(dir, name);
  const move = (from: string, to: string) => renameSync(file(from), file(to));
  const ssl = (...args: string[]) => execFileSync("openssl", args, {cwd: dir, stdio: "pipe"});
  const exportPhone = () => ssl("pkcs12", "-export", "-legacy", "-inkey", "tenant.key",
    "-in", "replacement.pem", "-passout", "pass:fixture", "-out", "tenant.p12");

  apple("share");
  android("grant");
  move("controller", "previous-controller");
  move("renewed-controller", "controller");
  for (const client of [android, apple]) client("legacyDenied");
  move("controller", "renewed-controller");
  move("previous-controller", "controller");
  for (const client of [android, apple]) client("legacyDenied");
  console.log("Original phone trust and grants work on renewed gate and still-valid return image");

  move("tenant.p12", "original.p12");
  ssl("x509", "-in", "tenant.pem", "-signkey", "tenant.key", "-set_serial", "43",
    "-days", "30", "-out", "replacement.pem");
  const original = new X509Certificate(readFileSync(file("tenant.cer")));
  const changed = new X509Certificate(readFileSync(file("replacement.pem")));
  assert.ok(changed.publicKey.equals(original.publicKey));
  assert.ok(!changed.raw.equals(original.raw));
  exportPhone();
  for (const client of [android, apple]) client("deny");
  move("original.p12", "tenant.p12");
  for (const client of [android, apple]) client("legacyDenied");
  console.log("Same-key replacement phone DER denied, original still admitted");

  rmSync(file("state"), {recursive: true});
  move("tenant.p12", "original.p12");
  move("tenant.cer", "original.cer");
  ssl("x509", "-in", "tenant.pem", "-signkey", "tenant.key", "-set_serial", "44",
    "-not_before", "20200101000000Z", "-not_after", "20210101000000Z", "-out", "replacement.pem");
  ssl("x509", "-in", "replacement.pem", "-outform", "DER", "-out", "tenant.cer");
  exportPhone();
  apple("share");
  android("rejectExpiredRequest");
  apple("grant");
  const clockless = process.env.EXPECT_CLOCKLESS_HOST === "1";
  apple(clockless ? "expiredPhoneAccepted" : "expiredPhoneRejected");
  assert.ok(!existsSync(file("pulses")));
  rmSync(file("state"), {recursive: true});
  move("original.p12", "tenant.p12");
  move("original.cer", "tenant.cer");
  console.log("Exact expired phone presented by macOS, host " + (clockless ? "accepted" : "rejected"));
}
