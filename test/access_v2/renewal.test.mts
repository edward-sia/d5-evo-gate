import assert from "node:assert/strict";
import { execFileSync, spawnSync } from "node:child_process";
import { createHash, X509Certificate } from "node:crypto";
import { existsSync, mkdirSync, mkdtempSync, readFileSync, readdirSync, rmSync, statSync, symlinkSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join, resolve } from "node:path";
import { after, test } from "node:test";

const tools = resolve(import.meta.dirname, "../../tools/access-v2");
const work = mkdtempSync(join(tmpdir(), "renew-test-"));
after(() => rmSync(work, { recursive: true, force: true }));
function identity(name: string) {
  const cwd = join(work, name);
  mkdirSync(cwd);
  execFileSync(process.execPath, [join(tools, "create-identity.mts")], { cwd, stdio: "pipe" });
  return join(cwd, ".gate-local/v2");
}
const current = identity("current"), other = identity("other");
const read = (dir: string, file: string) => readFileSync(join(dir, file));
const cert = (dir: string) => new X509Certificate(read(dir, "public/gate.der"));
const sha = (bytes: Buffer) => createHash("sha256").update(bytes).digest("hex");
const issuer = sha(read(current, "public/root.der"));
const pin = read(current, "public/pin.hex").toString().trim();

function run(tool: string, args: string[], status: number) {
  const result = spawnSync(process.execPath, [join(tools, tool + ".mts"), ...args], {
    cwd: work, encoding: "utf8", env: { ...process.env, TZ: "Australia/Melbourne" },
  });
  const log = result.stdout + result.stderr;
  assert.doesNotMatch(log, /PRIVATE KEY|gateKey\[\]|sensitive-filename/);
  assert.equal(result.status, status, log);
  return log;
}
function args(out: string, source = current, days = "120") {
  return ["--current", source, "--keys", current, "--pin", pin, "--issuer", issuer, "--days", days, "--out", out];
}
function snapshot(dir: string) {
  return readdirSync(dir, { recursive: true, encoding: "utf8" }).sort()
    .map(file => [file, statSync(join(dir, file)).isFile() ? sha(read(dir, file)) : "directory"]);
}

test("stages only private firmware and public phone inputs, keeps authority and supports a second renewal", () => {
  const before = snapshot(current), out = join(work, "candidate");
  run("renew-gate", args(out), 0);
  assert.deepEqual(readdirSync(out).sort(), ["gate_identity.h", "public"]);
  assert.deepEqual(readdirSync(join(out, "public")).sort(), ["gate.der", "pin.hex", "root.der", "server-name.txt"]);
  for (const file of ["", ...readdirSync(out, { recursive: true, encoding: "utf8" })])
    assert.equal(statSync(join(out, file)).mode & 0o077, 0);
  for (const file of ["pin.hex", "root.der", "server-name.txt"])
    assert.deepEqual(read(out, "public/" + file), read(current, "public/" + file));
  const old = cert(current), next = cert(out);
  assert.notEqual(next.serialNumber, old.serialNumber);
  assert.ok(next.validToDate > old.validToDate);
  assert.equal(next.subjectAltName, "DNS:gate.local");
  assert.deepEqual(next.keyUsage, ["1.3.6.1.5.5.7.3.1"]);
  assert.equal(next.ca, false);
  assert.ok(next.publicKey.equals(old.publicKey));
  assert.ok(next.verify(new X509Certificate(read(current, "public/root.der")).publicKey));
  const header = read(out, "gate_identity.h").toString().trim().split("\n");
  assert.equal(header[0], "static const unsigned char gateCert[] = {" + [...next.raw].join(",") + "};");
  assert.ok(header[1] === read(current, "gate_identity.h").toString().trim().split("\n")[1]);
  // At the old deadline a rollback would lose access. Verify without changing the clock.
  const verifyAt = (leaf: X509Certificate, when: number) => spawnSync("openssl", [
    "verify", "-trusted", join(current, "root.pem"), "-purpose", "sslserver", "-verify_hostname", "gate.local",
    "-attime", String(when / 1000),
  ], { input: leaf.toString() }).status;
  assert.equal(verifyAt(old, +old.validToDate - 1000), 0);
  assert.notEqual(verifyAt(old, +old.validToDate), 0);
  assert.equal(verifyAt(next, +old.validToDate), 0);
  assert.notEqual(verifyAt(next, +next.validToDate), 0);
  const firstCandidate = snapshot(out);
  run("renew-gate", args(out), 1);
  assert.deepEqual(snapshot(out), firstCandidate);
  run("renew-gate", args(join(work, "second"), out, "150"), 0);
  assert.deepEqual(snapshot(current), before);
});

test("requires independent trust, extension within issuer lifetime, and a fresh separate destination", () => {
  const out = join(work, "rejected");
  for (const flag of ["--pin", "--issuer"]) {
    const missing = args(out);
    missing.splice(missing.indexOf(flag), 2);
    run("renew-gate", missing, 1);
    const wrong = args(out);
    wrong[wrong.indexOf(flag) + 1] = "0".repeat(64);
    run("renew-gate", wrong, 1);
  }
  for (const days of ["0", "-1", "120.5", "30", "366"])
    run("renew-gate", args(out, current, days), 1);
  assert.equal(existsSync(out), false);
  const before = snapshot(current);
  symlinkSync(current, join(work, "alias"));
  for (const dir of [current, join(current, "nested"), join(work, "alias/nested"), join(current, "gate.key")])
    run("renew-gate", args(dir), 1);
  assert.deepEqual(snapshot(current), before);
});

test("rejects ambiguous parent traversal through a symlink before writing private output", () => {
  const intended = join(work, "intended"), other = join(work, "other-parent");
  mkdirSync(join(intended, "subdir"), {recursive: true});
  mkdirSync(other);
  symlinkSync(join(intended, "subdir"), join(other, "link"));
  const before = snapshot(current);
  run("renew-gate", args(other + "/link/../candidate"), 1);
  for (const parent of [intended, other]) assert.equal(existsSync(join(parent, "candidate")), false);
  assert.deepEqual(snapshot(current), before);
});

test("rejects mixed keys, firmware, public files and ambiguous DER without publishing", () => {
  const out = join(work, "mixed");
  for (const file of ["root.key", "gate.key", "gate_identity.h", "public/root.der", "public/gate.der",
                      "public/server-name.txt", "public/pin.hex"]) {
    const original = read(current, file);
    const replacement = file === "public/server-name.txt" ? "other.local\n" : read(other, file);
    try {
      writeFileSync(join(current, file), replacement);
      run("renew-gate", args(out), 1);
      assert.equal(existsSync(out), false);
      if (file.endsWith(".der")) {
        writeFileSync(join(current, file), Buffer.concat([original, original]));
        run("renew-gate", args(out), 1);
        assert.equal(existsSync(out), false);
      }
    } finally {
      writeFileSync(join(current, file), original);
    }
  }
});

test("reports inclusive 60/30/7 and expiry boundaries in UTC across Melbourne DST", () => {
  const end = "2027-04-05T00:00:00Z";
  for (const [at, expected] of [
    ["2027-02-03T23:59:59Z", "OK"], ["2027-02-04T00:00:00Z", "DUE-60"],
    ["2027-03-06T00:00:00Z", "DUE-30"], ["2027-03-29T00:00:00Z", "DUE-7"],
    ["2027-04-04T23:59:59Z", "DUE-7"], [end, "EXPIRED"],
  ]) {
    const report = run("expiry", ["--at", at, "--deadline", "profile=" + end], expected === "OK" ? 0 : 2);
    assert.ok(report.includes(expected), report);
    for (const date of ["2027-02-04", "2027-03-06", "2027-03-29", "2027-04-05"])
      assert.ok(report.includes(date + "T00:00:00"), report);
  }
});

test("inventories DER and PEM with manual deadlines, earliest first, and flags future validity", () => {
  const leaf = cert(current);
  const inputs = ["--cert", "issuer=" + join(current, "root.pem"), "--cert", "leaf=" + join(current, "public/gate.der"),
    "--deadline", "profile=2099-01-01T00:00:00Z"];
  const report = run("expiry", inputs, 0);
  assert.ok(report.includes("leaf") && report.indexOf("leaf") < report.indexOf("issuer") &&
    report.indexOf("issuer") < report.indexOf("profile"), report);
  assert.match(run("expiry", [...inputs, "--at", new Date(+leaf.validFromDate - 1000).toISOString()], 2), /FUTURE/);
  assert.match(run("expiry", [...inputs, "--at", leaf.validToDate.toISOString()], 2), /EXPIRED/);
});

test("inventory fails on missing, ambiguous, private or invalid inputs without echoing them", () => {
  const ambiguous = join(work, "sensitive-filename");
  writeFileSync(ambiguous, Buffer.concat([read(current, "root.pem"), read(current, "gate.key")]));
  const date = "profile=2027-01-01T00:00:00Z";
  for (const input of [[], ["--cert", "key=" + join(current, "gate.key")], ["--cert", "bundle=" + ambiguous],
      ["--deadline", "profile=2027-02-29T00:00:00Z"], ["--deadline", "profile=2027-01-01"],
      ["--deadline", date, "--deadline", date], ["--at", "invalid", "--deadline", date]])
    run("expiry", input, 1);
});

test("rejects an inconsistent private scalar even when embedded public bytes and header match", () => {
  const source = identity("bad-key");
  const key = read(source, "gate.key").toString();
  const der = Buffer.from(key.split("\n").slice(1, -2).join(""), "base64");
  // PKCS8 wraps the SEC1 key whose version INTEGER precedes the 32-byte private scalar.
  const marker = der.indexOf(Buffer.from("0201010420", "hex"));
  assert.ok(marker > 0);
  der[marker + 20] ^= 1;
  writeFileSync(join(source, "gate.key"), "-----BEGIN PRIVATE KEY-----\n" +
    der.toString("base64").match(/.{1,64}/g)!.join("\n") + "\n-----END PRIVATE KEY-----\n");
  const bytes = execFileSync("openssl", ["ec", "-in", "gate.key", "-outform", "DER"], { cwd: source, stdio: "pipe" });
  const first = read(source, "gate_identity.h").toString().split("\n")[0];
  writeFileSync(join(source, "gate_identity.h"), first + "\nstatic const unsigned char gateKey[] = {" + [...bytes].join(",") + "};\n");
  const out = join(work, "bad-key-output");
  run("renew-gate", ["--current", source, "--keys", source, "--pin", read(source, "public/pin.hex").toString().trim(),
    "--issuer", sha(read(source, "public/root.der")), "--days", "120", "--out", out], 1);
  assert.equal(existsSync(out), false);
});

test("rejects signed expired, future, wrong-name and foreign-issuer leaves even with matching firmware", () => {
  const stamp = (days: number) => new Date(Date.now() + days * 86400000).toISOString().replace(/[-:T]|\.\d+/g, "");
  for (const [label, start, end, name, signer] of [
    ["expired", -10, -1, "gate.local", current],
    ["future", 1, 10, "gate.local", current],
    ["wrong-name", 0, 10, "other.local", current],
    ["wrong-issuer", 0, 10, "gate.local", other],
  ] as const) {
    const source = join(work, label);
    mkdirSync(join(source, "public"), { recursive: true });
    for (const file of ["public/pin.hex", "public/root.der", "public/server-name.txt"])
      writeFileSync(join(source, file), read(current, file));
    writeFileSync(join(source, "index"), "");
    writeFileSync(join(source, "ca.cnf"), [
      "[ca]", "default_ca=issuer", "[issuer]", "database=index", "serial=serial", "new_certs_dir=.", "default_md=sha256",
      "policy=names", "x509_extensions=server", "[names]", "commonName=supplied", "[server]",
      "basicConstraints=critical,CA:FALSE", "keyUsage=critical,digitalSignature", "extendedKeyUsage=serverAuth",
      "subjectAltName=DNS:" + name, "",
    ].join("\n"));
    const leaf = new X509Certificate(execFileSync("openssl", ["ca", "-batch", "-notext", "-rand_serial",
      "-config", "ca.cnf", "-cert", join(signer, "root.pem"), "-keyfile", join(signer, "root.key"),
      "-in", join(current, "gate.csr"), "-startdate", stamp(start), "-enddate", stamp(end)],
      { cwd: source, stdio: "pipe" }));
    assert.ok(leaf.publicKey.equals(cert(current).publicKey));
    assert.ok(leaf.verify(new X509Certificate(read(signer, "root.pem")).publicKey));
    writeFileSync(join(source, "public/gate.der"), leaf.raw);
    const keyLine = read(current, "gate_identity.h").toString().split("\n")[1];
    writeFileSync(join(source, "gate_identity.h"), "static const unsigned char gateCert[] = {" +
      [...leaf.raw].join(",") + "};\n" + keyLine + "\n");
    const out = join(work, label + "-out");
    assert.match(run("renew-gate", args(out, source), 1), /current pin, leaf, chain/);
    assert.equal(existsSync(out), false);
  }
});
