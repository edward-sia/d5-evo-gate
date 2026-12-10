// Exercise the real migration reader, maximum table pages and recovery trust
// list using disposable certificates. This runs on the host, outside Git.
import { execFileSync } from "node:child_process";
import { createHash, X509Certificate } from "node:crypto";
import { mkdirSync, readFileSync, writeFileSync, statSync } from "node:fs";
import { join } from "node:path";
import assert from "node:assert/strict";
import { extractPartition } from "../../tools/access-v2/extract-partition.mts";
import { convertDirectory } from "../../tools/access-v2/migrate-registry.mts";

const sha = (bytes: Buffer) => createHash("sha256").update(bytes).digest();
function word(n: number) {
  const b = Buffer.alloc(4);
  b.writeUInt32BE(n);
  return b;
}

function maximumLeaf(dir: string, index: number) {
  // A noncritical extension pads the certificate. ECDSA signatures vary by
  // a few bytes, so adjust the padding and sign again until exactly 768.
  const key = join(dir, "capacity.key");
  execFileSync("openssl", [
    "genpkey",
    "-algorithm",
    "EC",
    "-pkeyopt",
    "ec_paramgen_curve:P-256",
    "-out",
    key,
  ]);
  let padding = 350;
  for (let attempt = 0; attempt < 80; attempt++) {
    const der = execFileSync("openssl", [
      "req",
      "-new",
      "-x509",
      "-key",
      key,
      "-sha256",
      "-outform",
      "DER",
      "-subj",
      "/CN=Capacity " + index,
      "-addext",
      "basicConstraints=critical,CA:FALSE",
      "-addext",
      "1.2.3.4=DER:" + "01".repeat(padding),
    ]);
    if (der.length === 768) return der;
    padding += 768 - der.length;
  }
  throw new Error("Could not produce a maximum-size test certificate");
}

export function capacity(dir: string) {
  const cwd = join(dir, "capacity");
  mkdirSync(cwd);
  const gateId = readFileSync(join(dir, ".gate-local/v2/public/pin.hex"), "utf8").trim();
  const gate = Buffer.from(gateId, "hex");
  const devices = Array.from({ length: 18 }, (_, i) => {
    const der = maximumLeaf(cwd, i);
    writeFileSync(join(cwd, i + ".cer"), der);
    const id = sha(new X509Certificate(der).publicKey.export({ format: "der", type: "spki" }));
    return Buffer.concat([
      id,
      Buffer.of(3, 0),
      der,
      Buffer.of(48),
      Buffer.alloc(48, 65),
      Buffer.of(24),
      Buffer.alloc(24, 66),
    ]);
  });
  const owner = devices[0].subarray(0, 32);
  const removed = devices[9].subarray(0, 32);
  const retired = Buffer.alloc(32, 91);
  const receipts = Array.from({ length: 8 }, (_, i) =>
    Buffer.concat([owner, Buffer.alloc(16, i + 1), Buffer.alloc(32, i + 1), word(20 - i)]),
  );
  const primary = Buffer.concat([
    Buffer.from("D5R\x01"),
    gate,
    word(20),
    Buffer.of(2),
    Buffer.alloc(32, 55),
    devices[0],
    Buffer.of(8),
    ...devices.slice(1, 9),
    Buffer.of(2),
    retired,
    removed,
    Buffer.of(8),
    ...receipts,
  ]);
  const ped = Buffer.concat([Buffer.from("D5P\x01"), gate, Buffer.alloc(864)]);
  const records = {
    primary,
    mirror: primary,
    seal: sha(primary),
    ped_primary: ped,
    ped_mirror: ped,
    ped_seal: sha(ped),
  };
  for (const [name, b] of Object.entries(records)) writeFileSync(join(cwd, name + ".bin"), b);
  const proof = join(cwd, "proof.json"),
    out = join(cwd, "converted");
  writeFileSync(
    proof,
    JSON.stringify({
      gateId,
      sourceSeal: sha(primary).toString("hex"),
      retiredOwners: [retired.toString("hex")],
      deletedTenants: [removed.toString("hex")],
    }),
  );
  convertDirectory(cwd, proof, out);
  execFileSync(join(dir, "unit"), ["capacity"], { cwd, stdio: "inherit" });
  // Optional, pinned Espressif generator. Size check only, no device I/O.
  if (process.env.NVS_PYTHON) {
    for (const folder of [out, join(cwd, "full")]) {
      execFileSync(
        process.env.NVS_PYTHON,
        ["-m", "esp_idf_nvs_partition_gen", "generate", "partition.csv", "gate.bin", "0x10000"],
        { cwd: folder, stdio: "inherit" },
      );
      assert.equal(statSync(join(folder, "gate.bin")).size, 65536);
      if (process.env.NVS_TOOL) {
        const records = extractPartition(join(folder, "gate.bin"), process.env.NVS_TOOL);
        for (const [key, value] of Object.entries(records))
          assert.deepEqual(value, readFileSync(join(folder, key + ".bin")));
        console.log("All six partition blobs round-tripped");
      }
    }
  }
}
