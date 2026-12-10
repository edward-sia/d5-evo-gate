// Host-only gate trust checks. No app inputs, sockets, phone or system clock changes.
import assert from "node:assert/strict";
import { execFileSync } from "node:child_process";
import { X509Certificate } from "node:crypto";
import { mkdtempSync, readFileSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { fileURLToPath } from "node:url";

process.umask(0o077);
const simulator = process.argv[2];
if (process.argv.length > 3 || (simulator !== undefined && !/^[0-9a-f-]{36}$/i.test(simulator)))
  throw new Error("Optional argument must identify a disposable booted iOS simulator");
const here = fileURLToPath(new URL(".", import.meta.url));
const repo = join(here, "../../..");
const java = join(repo, "android-app/access/src/main/java/com/newhaven/gate");
const work = mkdtempSync(join(tmpdir(), "gate-trust-"));
function run(tool: string, ...args: string[]) {
  return execFileSync(tool, args, {
    cwd: work, stdio: "pipe", encoding: "utf8", timeout: 120000, env: { ...process.env, TZ: "Australia/Melbourne" },
  });
}

const before = "2027-03-03T06:40:45Z";
const after = "2027-03-03T06:40:47Z";
const expiry = "20270303064046Z";
function fixtures() {
  const now = Date.now();
  const day = (offset: number) => new Date(now + offset * 86400000).toISOString().slice(0, 19).replace(/[-:T]/g, "") + "Z";
  const roots = [
    ["old", "20260101000000Z", "20271203064046Z"],
    ["next", "20260101000000Z", "20290101000000Z"],
    ["foreign", "20260101000000Z", "20290101000000Z"],
    ["current", day(-60), day(60)],
    ["expired", day(-60), day(-1)],
  ];
  for (const key of [...roots.map(([name]) => name), "gate", "other"]) {
    run("openssl", "genpkey", "-algorithm", "EC", "-pkeyopt", "ec_paramgen_curve:P-256", "-out", key + ".key");
  }
  function save(name: string) {
    const cert = new X509Certificate(readFileSync(join(work, name + ".pem")));
    writeFileSync(join(work, name + ".der"), cert.raw);
  }
  for (const [root, from, until] of roots) {
    run("openssl", "req", "-new", "-x509", "-key", root + ".key", "-subj", "/CN=Fixture " + root,
      "-not_before", from, "-not_after", until,
      "-addext", "basicConstraints=critical,CA:TRUE", "-addext", "keyUsage=critical,keyCertSign", "-out", root + ".pem");
    save(root);
  }
  function leaf(name: string, start: string, end: string, ca = "old", key = "gate", dns = "gate.local") {
    writeFileSync(join(work, "extensions"), [
      "basicConstraints=critical,CA:FALSE", "keyUsage=critical,digitalSignature",
      "extendedKeyUsage=serverAuth", "subjectAltName=DNS:" + dns, "",
    ].join("\n"));
    // The CN always matches. A wrong SAN must still be rejected.
    run("openssl", "req", "-new", "-key", key + ".key", "-subj", "/CN=gate.local", "-out", "request");
    run("openssl", "x509", "-req", "-in", "request", "-CA", ca + ".pem", "-CAkey", ca + ".key",
      "-not_before", start, "-not_after", end, "-extfile", "extensions", "-out", name + ".pem");
    save(name);
  }
  const start = "20270201000000Z", end = "20270501000000Z";
  leaf("original", "20261203064046Z", expiry);
  leaf("renewed", start, end);
  leaf("wrongName", start, end, "old", "gate", "other.local");
  leaf("wrongKey", start, end, "old", "other");
  leaf("wrongCA", start, end, "foreign");
  leaf("rotated", start, end, "next");
  leaf("wrongNextKey", start, end, "next", "other");
  leaf("spring", "20271002160000Z", "20271101000000Z");
  leaf("autumn", start, "20270403155959Z");
  // Deliberately outlive the anchor to probe platform behavior in isolation.
  leaf("outlivesCA", "20271101000000Z", "20280101000000Z");
  // The default app trust factory also runs against the unmodified host clock.
  leaf("live", day(-10), day(10), "current");
  leaf("past", day(-10), day(-1), "current");
  leaf("future", day(1), day(10), "current");
  leaf("different", day(-10), day(10), "current", "other");
  leaf("badSAN", day(-10), day(10), "current", "gate", "other.local");
  leaf("staleIssuer", day(-10), day(10), "expired");
}

type Decision = "accept" | "time" | "chain" | "identity" | "anchor-expiry";
const cases: { label: string, anchor: string, leaf: string, time: string, want: Decision }[] = [];
function check(label: string, leaf: string, time: string, want: Decision, anchor = "old") {
  cases.push({ label, anchor, leaf, time, want });
}
check("rollback before expiry", "original", before, "accept");
check("renewal before expiry", "renewed", before, "accept");
check("expired rollback", "original", after, "time");
check("renewal with expired bundled leaf", "renewed", after, "accept");
check("slow clock before renewal starts", "renewed", "2027-01-31T23:59:59Z", "time");
check("fast clock past renewal", "renewed", "2027-05-01T00:00:01Z", "time");
check("wrong DNS SAN", "wrongName", after, "identity");
check("same CA, different key", "wrongKey", after, "identity");
check("same name and key, foreign CA", "wrongCA", after, "chain");
// The Melbourne clock repeats 02:00 in April and skips 02:00 in October.
check("02:59:58 AEDT", "autumn", "2027-04-03T15:59:58Z", "accept");
check("02:00:00 AEST", "autumn", "2027-04-03T16:00:00Z", "time");
check("01:59:59 AEST", "spring", "2027-10-02T15:59:59Z", "time");
check("03:00:01 AEDT", "spring", "2027-10-02T16:00:01Z", "accept");
check("before CA expiry", "outlivesCA", "2027-12-03T06:40:45Z", "accept");
check("expired anchor with valid leaf", "outlivesCA", "2027-12-03T06:40:47Z", "anchor-expiry");
check("default valid", "live", "now", "accept", "current");
check("default expired", "past", "now", "time", "current");
check("default future", "future", "now", "time", "current");
check("default wrong key", "different", "now", "identity", "current");
check("default wrong name", "badSAN", "now", "identity", "current");
check("default wrong CA", "staleIssuer", "now", "chain", "current");
check("default expired anchor with valid leaf", "staleIssuer", "now", "anchor-expiry", "expired");

// Two independent single-root app configurations. The union below exists only
// in this test. Retiring the old issuer means using the next-only result.
const rotation = [
  ["renewed", "accept", "chain", true],
  ["rotated", "chain", "accept", true],
  ["wrongCA", "chain", "chain", false],
  ["wrongNextKey", "chain", "identity", false],
] as const;
const rotationStart = cases.length;
for (const [leaf, oldOnly, nextOnly] of rotation) {
  check("before rotation / " + leaf, leaf, after, oldOnly, "old");
  check("after retirement / " + leaf, leaf, after, nextOnly, "next");
}

function verify(platform: string, output: string) {
  const results = output.trim().split("\n");
  assert.equal(results.length, cases.length);
  for (const [i, { label, want }] of cases.entries()) {
    // Characterize the providers' disagreement. Never rely on anchor expiry
    // to retire an issuer, or issue a leaf beyond the CA's lifetime.
    const expected = want === "anchor-expiry" ? (platform === "JDK" ? "accept" : "time") : want;
    console.log(platform, label, results[i]);
    assert.equal(results[i], expected, platform + " " + label);
  }
  for (const [i, [leaf, , , overlap]] of rotation.entries()) {
    const first = rotationStart + i * 2;
    const accepted = results[first] === "accept" || results[first + 1] === "accept";
    assert.equal(accepted, overlap, platform + " simulated overlap / " + leaf);
  }
  console.log(platform, cases.length, "single-root checks and", rotation.length, "simulated overlap checks passed");
}

try {
  fixtures();
  writeFileSync(join(work, "cases"), cases.map(c => [c.anchor, c.leaf, c.time].join(" ")).join("\n") + "\n");
  run("javac", "-d", ".", join(java, "AccessProtocol.java"), join(java, "AccessTLS.java"), join(here, "NativeTrust.java"));
  verify("JDK", run("java", "-cp", ".", "com.newhaven.gate.NativeTrust"));
  run("swiftc", "-module-cache-path", join(work, "cache"), join(repo, "bench/iphone/GateTLS.swift"), join(here, "main.swift"), "-o", "apple");
  verify("macOS", run("./apple"));
  if (simulator) {
    const sdk = run("xcrun", "--sdk", "iphonesimulator", "--show-sdk-path").trim();
    const binary = join(work, "sim-apple");
    run("xcrun", "--sdk", "iphonesimulator", "swiftc", "-target", process.arch === "arm64"
      ? "arm64-apple-ios17.0-simulator" : "x86_64-apple-ios17.0-simulator", "-sdk", sdk,
      "-module-cache-path", join(work, "sim-cache"), join(repo, "bench/iphone/GateTLS.swift"),
      join(here, "main.swift"), "-o", binary);
    verify("iOS Simulator", run("xcrun", "simctl", "spawn", simulator, binary));
  }
} finally {
  rmSync(work, { recursive: true, force: true });
}
