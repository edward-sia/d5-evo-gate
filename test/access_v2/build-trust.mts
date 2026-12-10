// Run on the build Mac. No app install, signing or service inputs.
import assert from "node:assert/strict";
import { execFileSync, spawnSync } from "node:child_process";
import { cpSync, mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { fileURLToPath } from "node:url";

process.umask(0o077);
const repo = fileURLToPath(new URL("../../", import.meta.url));
const dir = mkdtempSync(join(tmpdir(), "newhaven-build-"));
const current = join(dir, ".gate-local/v2");
const pub = join(current, "public");
const ios = join(dir, "ios-app");
const android = join(dir, "android-app");
try {
  // Keep generated Gradle assets and temporary trust out of the caller's build.
  for (const path of ["gradlew", "gradle", "gradle.properties", "settings.gradle.kts",
    "build.gradle.kts", "app/build.gradle.kts", "access/build.gradle.kts"]) {
    cpSync(join(repo, "android-app", path), join(android, path), {recursive: true});
  }
  mkdirSync(ios);
  execFileSync(process.execPath, [join(repo, "tools/access-v2/create-identity.mts")], {cwd: dir});
  const pin = readFileSync(join(pub, "pin.hex"), "utf8").trim();
  const other = "0".repeat(64);
  function apple(ok: boolean, expected = pin) {
    const result = spawnSync("/bin/bash", [join(repo, "ios-app/V2/verify-public-trust.sh")], {
      env: {...process.env, SRCROOT: ios, CONFIGURATION: "Release", D5_V2_GATE_PIN: expected},
    });
    assert.ifError(result.error);
    assert.equal(result.status === 0, ok, "Unexpected Apple release trust decision");
  }
  function gradle(expected: string, rejection?: RegExp) {
    const result = spawnSync("./gradlew", ["--offline", "--console=plain", "-PgateV2=true",
      "-PgateTrustDir=" + pub, "-PgatePinHex=" + expected, ":access:prepareReleaseTrust"],
      {cwd: android, encoding: "utf8", env: {...process.env, ANDROID_USER_HOME: join(dir, "android")}});
    assert.ifError(result.error);
    const log = result.stdout + result.stderr;
    if (rejection) {
      assert.notEqual(result.status, 0);
      assert.match(log, rejection);
    } else {
      assert.equal(result.status, 0, "Android release trust task failed");
      assert.doesNotMatch(log, /:access:prepareReleaseTrust (UP-TO-DATE|FROM-CACHE)/,
        "A second build must recheck the current date even when files are unchanged");
    }
  }
  apple(true);
  apple(false, other);
  const name = join(pub, "server-name.txt");
  writeFileSync(name, "wrong.local\n");
  apple(false);
  writeFileSync(name, "gate.local\n");
  gradle(pin);
  gradle(pin);
  gradle(other, /independently checked/);

  for (const cert of ["root.der", "gate.der"]) {
    const file = join(pub, cert);
    const original = readFileSync(file);
    writeFileSync(file, Buffer.concat([original, Buffer.from("unexpected trailing bytes")]));
    apple(false);
    gradle(pin, /exactly one DER/);
    writeFileSync(file, original);
  }

  // Same key and issuer, wrong dates. Neither build may ship these inputs.
  for (const dates of [["20200101000000Z", "20200102000000Z"], ["20900101000000Z", "20900102000000Z"]]) {
    execFileSync("openssl", ["x509", "-req", "-in", "gate.csr", "-CA", "root.pem", "-CAkey", "root.key",
      "-set_serial", "42", "-extfile", "extensions", "-not_before", dates[0], "-not_after", dates[1],
      "-outform", "DER", "-out", "public/gate.der"], {cwd: current, stdio: "pipe"});
    apple(false);
    gradle(pin, /NotAfter|NotBefore|expired|not yet valid/i);
  }
  console.log("Both release build checks reject wrong pins and invalid dates. Repeated Android checks ran.");
} finally {
  rmSync(dir, {recursive: true, force: true});
}
