import { execFileSync } from "node:child_process";
import { createHash, X509Certificate } from "node:crypto";
import { mkdirSync, readFileSync, writeFileSync, statSync } from "node:fs";
import { join } from "node:path";
import assert from "node:assert/strict";

const sha = (bytes: Buffer) => createHash("sha256").update(bytes).digest();
function word(n: number) {
  const b = Buffer.alloc(4);
  b.writeUInt32BE(n);
  return b;
}

function writeRecords(directory: string, primary: Buffer, ped: Buffer) {
  const records = {
    primary, mirror: primary, seal: sha(primary),
    ped_primary: ped, ped_mirror: ped, ped_seal: sha(ped),
  };
  mkdirSync(directory);
  for (const [name, bytes] of Object.entries(records)) {
    writeFileSync(join(directory, name + ".bin"), bytes);
  }
}

function previousRoster(gate: Buffer, devices: Buffer[]) {
  const owner = devices[0].subarray(0, 32);
  const removed = devices[9].subarray(0, 32);
  const receipts = Array.from({length: 8}, (_, i) =>
    Buffer.concat([owner, Buffer.alloc(16, i + 1), Buffer.alloc(32, i + 1), word(20 - i)]));
  return Buffer.concat([
    Buffer.from("D5R\x01"), gate, word(20), Buffer.of(2), Buffer.alloc(32, 55),
    devices[0], Buffer.of(8), ...devices.slice(1, 9),
    Buffer.of(2), Buffer.alloc(32, 91), removed, Buffer.of(8), ...receipts,
  ]);
}

function maximumLeaf(dir: string, index: number) {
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
  const member = (der: Buffer, index: number) => Buffer.concat([der, Buffer.of(1), word(21 + index)]);
  const primary = Buffer.concat([
    Buffer.from("D5R\x02"), gate, word(29), Buffer.of(2), Buffer.alloc(32, 55),
    member(devices[0], 0), Buffer.of(8),
    ...devices.slice(1, 9).map((device, index) => member(device, index + 1)),
    Buffer.of(1), Buffer.alloc(32, 91), Buffer.of(0),
  ]);
  const ped = Buffer.concat([Buffer.from("D5P\x02"), gate, Buffer.alloc(17 * 24)]);
  writeRecords(join(cwd, "current"), primary, ped);
  writeRecords(join(cwd, "previous"), previousRoster(gate, devices),
    Buffer.concat([Buffer.from("D5P\x01"), gate, Buffer.alloc(9 * 96)]));
  execFileSync(join(dir, "unit"), ["capacity"], { cwd, stdio: "inherit" });
  if (process.env.NVS_PYTHON) {
    execFileSync(process.env.NVS_PYTHON,
      ["-m", "esp_idf_nvs_partition_gen", "generate", "partition.csv", "gate.bin", "0x10000"],
      { cwd: join(cwd, "full"), stdio: "inherit" });
    assert.equal(statSync(join(cwd, "full/gate.bin")).size, 65536);
  }
}
