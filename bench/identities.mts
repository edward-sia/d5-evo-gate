// Disposable identities for one isolated bench. Publish the complete set atomically.
import { execFileSync } from "node:child_process";
import { existsSync, mkdtempSync, readFileSync, renameSync, rmSync, writeFileSync } from "node:fs";
import { fileURLToPath } from "node:url";

process.chdir(fileURLToPath(new URL(".", import.meta.url)));
if (existsSync(".local")) throw new Error("Bench identities already exist. Reuse the matching set.");
process.umask(0o077);
const staging = mkdtempSync(".local-");
function openssl(...args: string[]) {
  execFileSync("openssl", args, { cwd: staging, stdio: ["ignore", "ignore", "inherit"] });
}
function key(name: string) {
  openssl("genpkey", "-algorithm", "EC", "-pkeyopt", "ec_paramgen_curve:P-256", "-out", name + ".key");
}
try {
  key("ca");
  openssl("req", "-new", "-x509", "-key", "ca.key", "-days", "30", "-subj", "/CN=Temporary bench CA",
    "-addext", "basicConstraints=critical,CA:TRUE", "-addext", "keyUsage=critical,keyCertSign", "-out", "ca.pem");
  for (const name of ["bench-gate", "client", "other"]) {
    key(name);
    const usage = name === "bench-gate" ? "serverAuth" : "clientAuth";
    writeFileSync(staging + "/extensions", [
      "basicConstraints=critical,CA:FALSE", "keyUsage=critical,digitalSignature",
      "extendedKeyUsage=" + usage, "subjectAltName=DNS:" + name, "",
    ].join("\n"));
    openssl("req", "-new", "-key", name + ".key", "-subj", "/CN=" + name, "-out", "request.csr");
    openssl("x509", "-req", "-in", "request.csr", "-CA", "ca.pem", "-CAkey", "ca.key",
      "-CAcreateserial", "-days", "30", "-extfile", "extensions", "-out", name + ".pem");
  }
  // Only the intended client's leaf is accepted, even if another leaf chains to the bench CA.
  const entries = [
    ["rootCert", "ca.pem", "x509"], ["gateCert", "bench-gate.pem", "x509"],
    ["gateKey", "bench-gate.key", "ec"], ["clientCert", "client.pem", "x509"],
  ];
  const header = entries.map(([symbol, file, command]) => {
    const der = execFileSync("openssl", [command, "-in", file, "-outform", "DER"], { cwd: staging });
    return "static const unsigned char " + symbol + "[] = {" + Array.from(der).join(",") + "};";
  });
  writeFileSync(staging + "/identities.h", header.join("\n") + "\n");
  rmSync(staging + "/ca.key");
  renameSync(staging, ".local");
} catch (error) {
  rmSync(staging, { recursive: true, force: true });
  throw error;
}
