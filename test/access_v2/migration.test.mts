import assert from "node:assert/strict";
import { test } from "node:test";
import { createHash } from "node:crypto";
import { readFileSync, mkdtempSync, rmSync, writeFileSync, existsSync } from "node:fs";
import { join } from "node:path";
import { tmpdir } from "node:os";
import { migrate, convertDirectory, inventory } from "../../tools/access-v2/migrate-registry.mts";

const v = JSON.parse(readFileSync(new URL("../fixtures/access-v2/wire.json", import.meta.url), "utf8"));
const hash = (b: Buffer) => createHash("sha256").update(b).digest();
const gate = Buffer.from(v.gateId, "hex"),
  owner = Buffer.from(v.phoneId, "hex");
const retired = Buffer.alloc(32, 33),
  removed = Buffer.alloc(32, 44);
const recovery = Buffer.alloc(32, 55);
const u32 = (n: number) => {
  const b = Buffer.alloc(4);
  b.writeUInt32BE(n);
  return b;
};

function fixture() {
  const person = Buffer.concat([owner, Buffer.from(v.grantRequest, "hex").subarray(56)]);
  const primary = Buffer.concat([
    Buffer.from("D5R\x01"),
    gate,
    u32(5),
    Buffer.of(2),
    recovery,
    person,
    Buffer.of(0, 2),
    retired,
    removed,
    Buffer.of(4),
    ...[5, 4, 3, 2].flatMap((n) => [owner, Buffer.alloc(16, n), Buffer.alloc(32, n), u32(n)]),
  ]);
  const ped_primary = Buffer.concat([
    Buffer.from("D5P\x01"),
    gate,
    removed,
    Buffer.alloc(16, 7),
    Buffer.alloc(900 - 84),
  ]);
  const records = {
    primary,
    mirror: Buffer.from(primary),
    seal: hash(primary),
    ped_primary,
    ped_mirror: Buffer.from(ped_primary),
    ped_seal: hash(ped_primary),
  };
  const evidence = {
    gateId: v.gateId,
    sourceSeal: hash(primary).toString("hex"),
    retiredOwners: [retired.toString("hex")],
    deletedTenants: [removed.toString("hex")],
  };
  return { records, evidence };
}

test("preserves gate, cutoff, recovery and retired owner, drops tenant history, raises revision", () => {
  const { records, evidence } = fixture();
  const original = Buffer.from(records.primary);
  const next = migrate(records, evidence);
  assert.deepEqual(records.primary, original);
  assert.equal(next.primary[3], 2);
  assert.equal(next.primary.readUInt32BE(36), 6);
  assert.deepEqual(next.primary.subarray(40, 73), Buffer.concat([Buffer.of(2), recovery]));
  assert(next.primary.includes(owner) && next.primary.includes(retired) && !next.primary.includes(removed));
  assert.deepEqual(next.mirror, next.primary);
  assert.deepEqual(next.seal, hash(next.primary));
  assert.deepEqual(next.ped_primary, Buffer.concat([Buffer.from("D5P\x02"), gate, Buffer.alloc(408)]));
  assert.deepEqual(next.ped_mirror, next.ped_primary);
  assert.deepEqual(next.ped_seal, hash(next.ped_primary));
  assert.throws(() => migrate(next, { ...evidence, sourceSeal: next.seal.toString("hex") }));
});

test("refuses ambiguous, overlapping, short, foreign or stale classifications", () => {
  const { records, evidence: e } = fixture();
  for (const change of [
    { retiredOwners: [] },
    { deletedTenants: [] },
    { deletedTenants: e.retiredOwners },
    { deletedTenants: [e.deletedTenants[0].slice(0, 12)] },
    { deletedTenants: [v.phoneId] },
    { gateId: v.phoneId },
    { sourceSeal: v.gateId },
  ])
    assert.throws(() => migrate(records, { ...e, ...change }));
});

test("refuses missing, interrupted and damaged stores even when a single copy looks valid", () => {
  for (const key of Object.keys(fixture().records) as (keyof ReturnType<typeof fixture>["records"])[]) {
    const { records, evidence } = fixture();
    assert.throws(() => migrate({ ...records, [key]: Buffer.alloc(0) }, evidence));
    const changed = Buffer.from(records[key]);
    changed[0] ^= 1;
    assert.throws(() => migrate({ ...records, [key]: changed }, evidence));
  }
  for (const offset of [3, 40, 73]) {
    const { records, evidence } = fixture();
    records.primary[offset] ^= 255;
    records.mirror = Buffer.from(records.primary);
    records.seal = hash(records.primary);
    assert.throws(() => migrate(records, { ...evidence, sourceSeal: records.seal.toString("hex") }));
  }
});

test("writes a separate complete staging directory once and never overwrites the source", () => {
  const d = mkdtempSync(join(tmpdir(), "gate-migration-"));
  try {
    const { records, evidence } = fixture();
    for (const [k, b] of Object.entries(records)) writeFileSync(join(d, k + ".bin"), b);
    const proof = join(d, "classification.json"),
      out = join(d, "converted");
    writeFileSync(proof, JSON.stringify(evidence));
    convertDirectory(d, proof, out);
    assert(existsSync(join(out, "partition.csv")));
    assert.throws(() => convertDirectory(d, proof, out));
    assert.deepEqual(readFileSync(join(d, "primary.bin")), records.primary);
    assert.deepEqual(readFileSync(join(out, "primary.bin")), migrate(records, evidence).primary);
  } finally {
    rmSync(d, { recursive: true, force: true });
  }
});

test("inventory never guesses a removed role and an unfinished review blocks conversion", () => {
  const { records, evidence } = fixture();
  const draft = inventory(records);
  assert.equal(draft.sourceSeal, evidence.sourceSeal);
  assert.deepEqual(draft.unclassified, [...evidence.retiredOwners, ...evidence.deletedTenants]);
  assert.throws(() => migrate(records, { ...draft, ...evidence }));
  assert.doesNotThrow(() => migrate(records, { ...draft, ...evidence, unclassified: [] }));
});

test("an earlier owner receipt overrides an incorrect tenant classification", () => {
  const { records, evidence } = fixture();
  retired.copy(records.primary, records.primary.length - 84);
  records.mirror = Buffer.from(records.primary);
  records.seal = hash(records.primary);
  evidence.sourceSeal = records.seal.toString("hex");
  assert.doesNotThrow(() => migrate(records, evidence));
  assert.throws(() =>
    migrate(records, {
      ...evidence,
      retiredOwners: [],
      deletedTenants: [...evidence.retiredOwners, ...evidence.deletedTenants],
    }),
  );
});

test("migration starts shared access off even if the source recorded grace", () => {
  const { records, evidence } = fixture();
  records.primary[40] = 1;
  records.mirror = Buffer.from(records.primary);
  records.seal = hash(records.primary);
  evidence.sourceSeal = records.seal.toString("hex");
  assert.equal(migrate(records, evidence).primary[40], 0);
});
