// Run from any directory on macOS 15+ with JDK 17+, Xcode and OpenSSL 3.
// Build a disposable copy so synthetic identities never enter a board build.
import { execFileSync, spawnSync } from "node:child_process";
import { generateKeyPairSync } from "node:crypto";
import { cpSync, existsSync, mkdtempSync, readdirSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join, resolve } from "node:path";
import { fileURLToPath } from "node:url";
import assert from "node:assert/strict";

if (!process.env.MBED_DIR) throw new Error("Set MBED_DIR to a built Mbed TLS 2.28 tree or 4.1 installation");
const mbed = resolve(process.env.MBED_DIR);
const library = existsSync(join(mbed, "lib/libmbedtls.a")) ? "lib" : "library";
const source = fileURLToPath(new URL("../", import.meta.url));
process.umask(0o077);
const dir = mkdtempSync(join(tmpdir(), "gate-phone-test-"));
const sockets = mkdtempSync("/tmp/d5tls-");
function run(command: string, args: string[], input?: Buffer) {
  return execFileSync(command, args, { cwd: dir, input, timeout: 60000 });
}
try {
  for (const name of ["src", "identities.mts", "phones.mts"]) cpSync(join(source, name), join(dir, name), { recursive: true });
  run(process.execPath, ["identities.mts"]);
  const swift = ["-warnings-as-errors", join(source, "iphone/GateTLS.swift")];
  run("swiftc", [...swift, join(source, "iphone/PhoneIdentity.swift"), join(source, "test/IssueFixture.swift"), "-o", "issue"]);
  run("swiftc", [...swift, join(source, "test/AppleProbe.swift"), "-o", "apple"]);
  run("javac", ["-d", ".", join(source, "android/src/main/java/com/newhaven/bench/ProbeTLS.java"), join(source, "test/JavaProbe.java")]);
  const { privateKey } = generateKeyPairSync("ec", { namedCurve: "prime256v1" });
  const jwk = privateKey.export({ format: "jwk" });
  const raw = Buffer.concat([Buffer.from([4]), ...[jwk.x!, jwk.y!, jwk.d!].map(v => Buffer.from(v, "base64url"))]);
  writeFileSync(join(dir, "apple.key"), privateKey.export({ format: "pem", type: "pkcs8" }));
  writeFileSync(join(dir, "apple.cer"), run("./issue", [], raw));
  run("openssl", ["x509", "-inform", "DER", "-in", "apple.cer", "-out", "apple.pem"]);
  run("openssl", ["req", "-new", "-x509", "-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:P-256",
    "-noenc", "-subj", "/CN=D5 Bench Android", "-addext", "basicConstraints=critical,CA:FALSE",
    "-keyout", "java.key", "-out", "java.pem"]);
  run(process.execPath, ["phones.mts", "apple.cer", "java.pem"]);
  cpSync(join(source, "test/host.cpp"), join(dir, "test/host.cpp"));
  run("c++", ["-std=c++11", "-DD5_PHONE_BENCH", "-I" + join(mbed, "include"),
    join(dir, "test/host.cpp"), "-L" + join(mbed, library), "-lmbedtls", "-lmbedx509", "-lmbedcrypto", "-o", ".local/host"]);
  for (const name of ["apple", "java", ".local/other", ".local/client"]) {
    run("openssl", ["pkcs12", "-export", "-legacy", "-inkey", name + ".key", "-in", name + ".pem",
      "-passout", "pass:fixture", "-out", name + ".p12"]);
  }

  const env = { ...process.env, TMPDIR: sockets };
  for (const [flag, reason] of [
    ["--wrong-root", "Gate certificate validation failed"],
    ["--wrong-name", "Gate certificate validation failed"],
    ["--disconnect", "Connection ended before acknowledgement"],
  ]) {
    const result = spawnSync("./apple", ["apple.p12", flag], { cwd: dir, env, timeout: 10000, encoding: "utf8" });
    if (result.error) throw result.error;
    assert.equal(result.status, 1, result.stderr);
    assert.ok(result.stderr.includes(reason), result.stderr);
    assert.ok(!result.stderr.includes("Acknowledged"));
    assert.deepEqual(readdirSync(sockets), []);
    console.log("apple", flag, reason);
  }
  for (const [name, command, args] of [
    ["apple", "./apple", []], ["java", "java", ["-cp", ".", "com.newhaven.bench.JavaProbe"]],
  ] as const) {
    for (const [file, wrong, expected] of [
      [name, false, "acknowledged"], [name, true, "Wrong gate pin"],
      [".local/other", false, "Wrong bench client"], [".local/client", false, "acknowledged"],
    ] as const) {
      const result = spawnSync(command, [...args, file + ".p12", ...(wrong ? ["--wrong-pin"] : [])],
        { cwd: dir, env, timeout: 10000, encoding: "utf8" });
      if (result.error) throw result.error;
      const log = result.stdout + result.stderr;
      assert.equal(result.status === 0, expected === "acknowledged", log);
      assert.ok(log.includes(expected), log);
      if (expected !== "acknowledged") assert.ok(!log.includes("Acknowledged"), log);
      assert.deepEqual(readdirSync(sockets), []);
      console.log(name, file, expected);
    }
  }
} finally {
  rmSync(sockets, { recursive: true, force: true });
  rmSync(dir, { recursive: true, force: true });
}
