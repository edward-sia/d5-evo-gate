// Offline only. Input is the six current access namespace blobs from a
// verified schema 1 snapshot. No serial access, flash operations or key export.
import { createHash, X509Certificate } from "node:crypto";
import { mkdirSync, readFileSync, writeFileSync } from "node:fs";
import { join } from "node:path";

const names = ["primary", "mirror", "seal", "ped_primary", "ped_mirror", "ped_seal"] as const;
type Records = Record<(typeof names)[number], Buffer>;
type Classification = {
  gateId: string;
  sourceSeal: string;
  unclassified?: string[];
  retiredOwners: string[];
  deletedTenants: string[];
};

function requireValid(ok: boolean, reason = "Invalid schema 1 records"): asserts ok {
  if (!ok) throw new Error(reason);
}

function hash(data: Buffer) {
  return createHash("sha256").update(data).digest();
}
function nonzero(data: Buffer) {
  return data.some((b) => b !== 0);
}
function word(n: number) {
  const b = Buffer.alloc(4);
  b.writeUInt32BE(n);
  return b;
}

class Reader {
  bytes: Buffer;
  constructor(data: Buffer) {
    this.bytes = data;
  }
  take(size: number) {
    requireValid(size <= this.bytes.length);
    const result = this.bytes.subarray(0, size);
    this.bytes = this.bytes.subarray(size);
    return result;
  }
  byte() {
    return this.take(1)[0];
  }
  revision() {
    return this.take(4).readUInt32BE();
  }
  id() {
    const bytes = this.take(32);
    requireValid(nonzero(bytes));
    return bytes.toString("hex");
  }
  text(max: number, required: boolean) {
    const length = this.byte();
    requireValid(length <= max);
    const text = new TextDecoder("utf-8", { fatal: true, ignoreBOM: true }).decode(this.take(length));
    requireValid(
      (!required || !!text.length) &&
        !text.startsWith(" ") &&
        !text.endsWith(" ") &&
        !/[\p{Cc}\u061c\u200e\u200f\u202a-\u202e\u2066-\u2069]/u.test(text),
    );
  }
  done() {
    requireValid(this.bytes.length === 0);
  }
}

function checkCopies(primary: Buffer, mirror: Buffer, seal: Buffer) {
  requireValid(primary.equals(mirror) && hash(primary).equals(seal), "Copies or seal disagree");
}

// Classification is a separate operator attestation. A schema 1 removal ID
// alone cannot establish whether that key ever owned the gate.
function readSource(old: Records) {
  checkCopies(old.primary, old.mirror, old.seal);
  checkCopies(old.ped_primary, old.ped_mirror, old.ped_seal);

  const r = new Reader(old.primary);
  requireValid(r.take(4).equals(Buffer.from("D5R\x01")), "Expected schema 1");
  const gate = r.take(32);
  requireValid(nonzero(gate));
  const revision = r.revision(),
    legacy = r.byte(),
    verifier = r.take(32);
  requireValid(revision > 0 && legacy <= 2 && nonzero(verifier));
  const active = new Set<string>();
  let next = revision;
  function device() {
    const start = r.bytes;
    const id = r.id();
    requireValid(!active.has(id));
    active.add(id);
    const length = r.take(2).readUInt16BE();
    requireValid(length > 0 && length <= 768);
    const der = r.take(length),
      cert = new X509Certificate(der);
    const key = cert.publicKey;
    requireValid(
      cert.raw.equals(der) &&
        cert.issuer === cert.subject &&
        cert.verify(key) &&
        key.asymmetricKeyDetails?.namedCurve === "prime256v1" &&
        hash(key.export({ type: "spki", format: "der" })).toString("hex") === id,
      "Invalid phone identity",
    );
    r.text(48, true);
    r.text(24, false);
    requireValid(++next < 0xffffffff, "Insufficient revision space");
    return Buffer.concat([start.subarray(0, start.length - r.bytes.length), Buffer.of(1), word(next)]);
  }
  const owner = device(),
    count = r.byte();
  requireValid(count <= 8);
  const tenants = Array.from({ length: count }, device);
  const removedCount = r.byte();
  requireValid(count + removedCount <= 32);
  const removed = new Set<string>();
  for (let i = 0; i < removedCount; i++) {
    const id = r.id();
    requireValid(!active.has(id) && !removed.has(id));
    removed.add(id);
  }
  const previousActors = new Set<string>();
  const receipts = r.byte(),
    seen = new Set<string>();
  requireValid(receipts === Math.min(revision - 1, 8));
  for (let i = 0; i < receipts; i++) {
    const actor = r.id(),
      id = r.take(16);
    if (actor !== owner.subarray(0, 32).toString("hex")) previousActors.add(actor);
    requireValid(
      nonzero(id) && !seen.has(id.toString("hex")) && nonzero(r.take(32)) && r.revision() === revision - i,
    );
    seen.add(id.toString("hex"));
  }
  r.done();

  const ledger = new Reader(old.ped_primary);
  requireValid(ledger.take(4).equals(Buffer.from("D5P\x01")) && ledger.take(32).equals(gate));
  const actors = new Set<string>();
  for (let i = 0; i < 9; i++) {
    const actor = ledger.take(32),
      id = actor.toString("hex");
    const requests = Array.from({ length: 4 }, () => ledger.take(16));
    if (!nonzero(actor)) {
      requireValid(!requests.some(nonzero));
      continue;
    }
    requireValid((active.has(id) || removed.has(id)) && !actors.has(id));
    actors.add(id);
    const used = requests.filter(nonzero);
    requireValid(
      used.length > 0 &&
        requests.slice(0, used.length).every(nonzero) &&
        new Set(used.map((x) => x.toString("hex"))).size === used.length,
    );
  }
  ledger.done();

  return { gate, next, legacy, verifier, owner, count, tenants, removed, previousActors };
}

export function inventory(old: Records): Classification {
  const { gate, removed } = readSource(old);
  return {
    gateId: gate.toString("hex"),
    sourceSeal: old.seal.toString("hex"),
    unclassified: [...removed],
    retiredOwners: [],
    deletedTenants: [],
  };
}

export function migrate(old: Records, proof: Classification): Records {
  const { gate, next, legacy, verifier, owner, count, tenants, removed, previousActors } = readSource(old);
  requireValid(proof.sourceSeal === old.seal.toString("hex"), "Stale classification");
  requireValid(proof.gateId === gate.toString("hex"), "Gate mismatch");
  requireValid(
    proof.unclassified === undefined || (Array.isArray(proof.unclassified) && !proof.unclassified.length),
    "Unclassified removals remain",
  );
  requireValid(Array.isArray(proof.retiredOwners) && Array.isArray(proof.deletedTenants));
  const classified = [...proof.retiredOwners, ...proof.deletedTenants];
  requireValid(
    classified.length === removed.size &&
      new Set(classified).size === removed.size &&
      classified.every((id) => removed.has(id)),
    "Classify every removed full ID exactly once",
  );
  requireValid(proof.retiredOwners.length < 32, "Preserve owner recovery capacity before migration");
  for (const actor of previousActors)
    requireValid(proof.retiredOwners.includes(actor), "Receipt contradicts owner history");

  // Every live generation is above the old revision. The new wire version
  // rejects old requests. No prior receipt is usable in this generation.
  const retired = proof.retiredOwners.map((id) => Buffer.from(id, "hex"));
  const primary = Buffer.concat([
    Buffer.from("D5R\x02"),
    gate,
    word(next),
    Buffer.of(legacy === 2 ? 2 : 0), // Preserve permanent retirement. Fresh owner consent for grace.
    verifier,
    owner,
    Buffer.of(count),
    ...tenants,
    Buffer.of(retired.length),
    ...retired,
    Buffer.of(0),
  ]);
  const ped_primary = Buffer.concat([Buffer.from("D5P\x02"), gate, Buffer.alloc(17 * 24)]);
  return {
    primary,
    mirror: primary,
    seal: hash(primary),
    ped_primary,
    ped_mirror: ped_primary,
    ped_seal: hash(ped_primary),
  };
}

function readRecords(input: string): Records {
  return Object.fromEntries(names.map((k) => [k, readFileSync(join(input, k + ".bin"))])) as Records;
}
export function convertDirectory(input: string, classification: string, output: string) {
  const records = readRecords(input);
  const next = migrate(records, JSON.parse(readFileSync(classification, "utf8")));
  mkdirSync(output, { mode: 0o700 });
  const csv = ["key,type,encoding,value", "access,namespace,,"];
  for (const k of names) {
    writeFileSync(join(output, k + ".bin"), next[k], { flag: "wx", mode: 0o600 });
    csv.push(k + ",file,binary," + k + ".bin");
  }
  // A partial output directory without this final manifest is unusable.
  writeFileSync(join(output, "partition.csv"), csv.join("\n") + "\n", { flag: "wx", mode: 0o600 });
}

if (import.meta.main) {
  process.umask(0o077);
  try {
    if (process.argv.length !== 5)
      throw new Error("Usage: migrate-registry.mts INPUT CLASSIFICATION.json NEW_OUTPUT");
    if (process.argv[2] === "--inventory") {
      const draft = inventory(readRecords(process.argv[3]));
      writeFileSync(process.argv[4], JSON.stringify(draft, null, 2) + "\n", { flag: "wx", mode: 0o600 });
      console.log("Private inventory created. Verify gate, source and each earlier role independently.");
      process.exit(0);
    }
    convertDirectory(process.argv[2], process.argv[3], process.argv[4]);
    console.log(
      "Offline conversion complete. Verify the staged records before any separately approved migration.",
    );
  } catch (error) {
    // Do not echo malformed JSON, certificates, paths or recovery data.
    console.error(
      error instanceof Error && error.constructor === Error
        ? error.message
        : "Invalid or unavailable migration input/output",
    );
    process.exitCode = 1;
  }
}
