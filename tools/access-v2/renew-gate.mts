// Offline routine leaf renewal only. Supply BOTH digests from independent deployment records.
import { execFileSync } from "node:child_process";
import { createHash, createPrivateKey, randomBytes, X509Certificate } from "node:crypto";
import { lstatSync, mkdirSync, readFileSync, realpathSync, rmSync, writeFileSync } from "node:fs";
import { basename, dirname, join, relative, resolve, sep } from "node:path";
import { parseArgs } from "node:util";

process.umask(0o077);
const server = "gate.local";
const usage = "Usage: renew-gate.mts --current DIR --keys DIR --pin SPKI_SHA256 --issuer ROOT_DER_SHA256 --days N --out NEW_DIR";
let stage = usage;
function check(ok: boolean) {
  if (!ok) throw new Error();
}
function read(dir: string, name: string) {
  const file = join(dir, name);
  check(lstatSync(file).isFile());
  return readFileSync(file);
}
function der(bytes: Buffer) {
  const cert = new X509Certificate(bytes);
  check(cert.raw.equals(bytes));
  return cert;
}
function sha(bytes: Buffer) {
  return createHash("sha256").update(bytes).digest("hex");
}
function header(cert: X509Certificate, key: Buffer) {
  const array = (name: string, bytes: Buffer) =>
    "static const unsigned char " + name + "[] = {" + [...bytes].join(",") + "};\n";
  return array("gateCert", cert.raw) + array("gateKey", key);
}

function renew() {
  const { values, tokens } = parseArgs({
    options: {
      current: { type: "string" }, keys: { type: "string" }, pin: { type: "string" },
      issuer: { type: "string" }, days: { type: "string" }, out: { type: "string" },
    }, tokens: true,
  });
  const { pin, issuer, days } = values;
  if (tokens.length !== 6 || !values.current || !values.keys || !values.out ||
      !pin || !issuer || !days || !/^[1-9][0-9]*$/.test(days)) throw new Error();

  stage = "Check input directories and use a new destination outside both.";
  // Resolving ".." lexically before following a symlink could publish the
  // private header under a different parent from the one the operator chose.
  check(!values.out.split(sep).includes(".."));
  const current = realpathSync.native(values.current), keys = realpathSync.native(values.keys);
  const requested = resolve(values.out);
  const out = join(realpathSync.native(dirname(requested)), basename(requested));
  for (const dir of [current, keys]) check(relative(dir, out).startsWith(".." + sep));

  stage = "Check the current public files, independent pin, root digest and gate.local name.";
  const pub = join(current, "public");
  check(lstatSync(pub).isDirectory());
  const root = der(read(pub, "root.der")), old = der(read(pub, "gate.der"));
  check(sha(root.raw) === issuer && root.ca && root.checkIssued(root) && root.verify(root.publicKey));
  check(read(pub, "pin.hex").equals(Buffer.from(pin + "\n")));
  check(read(pub, "server-name.txt").equals(Buffer.from(server + "\n")));

  stage = "Check gate.key, root.key and the current firmware header against public trust.";
  const key = createPrivateKey(read(keys, "gate.key"));
  const ca = createPrivateKey(read(keys, "root.key"));
  for (const k of [key, ca]) check(k.asymmetricKeyDetails?.namedCurve === "prime256v1");
  check(root.checkPrivateKey(ca) && !root.checkPrivateKey(key));
  const keyBytes = key.export({ format: "der", type: "sec1" });
  check(read(current, "gate_identity.h").equals(Buffer.from(header(old, keyBytes))));

  stage = "Choose a lifetime that extends the current leaf and ends before issuer expiry.";
  const end = Date.now() + Number(days) * 86400000;
  check(end > +old.validToDate && end < +root.validToDate);

  // Exclusive reservation. Never remove a destination we did not create.
  stage = "Use a fresh output directory under a trusted private parent.";
  mkdirSync(out, { mode: 0o700 });
  try {
    const write = (name: string, bytes: string | Buffer) =>
      writeFileSync(join(out, name), bytes, { flag: "wx", mode: 0o600 });
    const openssl = (...args: string[]) =>
      execFileSync("openssl", args, { cwd: out, stdio: ["ignore", "pipe", "pipe"] });
    stage = "Check that OpenSSL 3 is on PATH.";
    check(openssl("version").toString().startsWith("OpenSSL 3."));
    // checkPrivateKey compares embedded public bytes. Also prove the private
    // scalars match, including the exact SEC1 bytes destined for firmware.
    stage = "Check both private keys for corruption.";
    execFileSync("openssl", ["pkey", "-inform", "DER", "-check", "-noout"],
      { input: keyBytes, stdio: "pipe" });
    openssl("pkey", "-in", join(keys, "root.key"), "-passin", "pass:", "-check", "-noout");
    mkdirSync(join(out, "work"));
    write("work/root.pem", root.toString());
    function verify(leaf: X509Certificate, file: string) {
      check(!leaf.ca && leaf.subjectAltName === "DNS:" + server && leaf.checkPrivateKey(key));
      check(sha(leaf.publicKey.export({ type: "spki", format: "der" })) === pin);
      check(leaf.checkIssued(root) && leaf.verify(root.publicKey) && leaf.validToDate <= root.validToDate);
      write(file, leaf.toString());
      openssl("verify", "-trusted", "work/root.pem", "-check_ss_sig", "-x509_strict",
        "-purpose", "sslserver", "-verify_hostname", server, file);
    }
    stage = "Check the current pin, leaf, chain, hostname, validity and system clock.";
    verify(old, "work/old.pem");

    stage = "Issuance or verification failed. Check issuer custody, validity and OpenSSL.";
    write("work/public.pem", old.publicKey.export({ type: "spki", format: "pem" }));
    write("work/extensions", [
      "basicConstraints=critical,CA:FALSE", "keyUsage=critical,digitalSignature",
      "extendedKeyUsage=serverAuth", "subjectAltName=DNS:" + server, "",
    ].join("\n"));
    // Explicit random serial avoids creating or modifying any issuer serial file.
    const next = der(openssl("x509", "-new", "-force_pubkey", "work/public.pem",
      "-subj", "/CN=" + server, "-CA", "work/root.pem", "-CAkey", join(keys, "root.key"),
      "-passin", "pass:", "-set_serial", "0x" + randomBytes(19).toString("hex"),
      "-sha256", "-days", days, "-extfile", "work/extensions", "-outform", "DER"));
    verify(next, "work/next.pem");
    check(next.serialNumber !== old.serialNumber && next.validToDate > old.validToDate &&
      next.validToDate < root.validToDate && next.validFromDate >= root.validFromDate);
    rmSync(join(out, "work"), { recursive: true });

    stage = "Could not finish the candidate. Discard incomplete output.";
    mkdirSync(join(out, "public"));
    write("public/root.der", root.raw);
    write("public/gate.der", next.raw);
    write("public/server-name.txt", server + "\n");
    write("public/pin.hex", pin + "\n");
    write("gate_identity.h", header(next, keyBytes));
    console.log("Verified candidate only. Gate expiry UTC", old.validToDate.toISOString(),
      "->", next.validToDate.toISOString(), "Issuer expiry UTC", root.validToDate.toISOString());
  } catch (error) {
    rmSync(out, { recursive: true, force: true });
    throw error;
  }
}

try {
  renew();
} catch {
  // Never echo key material, subprocess diagnostics or operator paths.
  console.error("Renewal stopped.", stage);
  process.exitCode = 1;
}
