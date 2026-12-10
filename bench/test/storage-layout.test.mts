import assert from "node:assert/strict";
import { mkdtempSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { test } from "node:test";
import { compileTable, rehearse, verifyTransition } from "../modern/check-layout.mts";

const compiler = process.env.ESP_PARTITION_TOOL;
if (!compiler) throw new Error("Set ESP_PARTITION_TOOL to Espressif's gen_esp32part.py");
const candidate = compileTable(compiler);
const scratch = mkdtempSync(join(tmpdir(), "gate-layout-"));
const original = Buffer.alloc(0x400000, 0xff);
try {
  const csv = join(scratch, "installed.csv");
  writeFileSync(csv, [
    "nvs,data,nvs,0x9000,0x5000",
    "otadata,data,ota,0xe000,0x2000",
    "app0,app,ota_0,0x10000,0x140000",
    "app1,app,ota_1,0x150000,0x140000",
    "spiffs,data,spiffs,0x290000,0x160000",
    "coredump,data,coredump,0x3f0000,0x10000",
  ].join("\n") + "\n");
  compileTable(compiler, csv).copy(original, 0x8000);
} finally {
  rmSync(scratch, { recursive: true, force: true });
}

// Nonblank sentinels include the unused tail of the partition-table sector.
for (const offset of [0x1000, 0x8fff, 0x9000, 0xe000, 0x10000, 0x150000, 0x3f0000]) {
  original[offset] = 0x42;
}

test("rehearsal preserves both input images and reverses the table-only transition", () => {
  const a = Buffer.from(original);
  const b = Buffer.from(original);
  rehearse(a, b, candidate);
  assert.ok(a.equals(original) && b.equals(original));
});

test("incomplete, inconsistent and unfamiliar backups stop the rehearsal", () => {
  const short = original.subarray(0, -1);
  assert.throws(() => rehearse(short, short, candidate), /4 MiB/);
  const changed = Buffer.from(original);
  changed[0x8000] ^= 1;
  assert.throws(() => rehearse(original, changed, candidate), /differ/);
  assert.throws(() => rehearse(changed, changed, candidate), /installed table/);
  assert.throws(() => rehearse(original, original, original.subarray(0x8000, 0x8c00)), /candidate table/);
});

test("any occupied SPIFFS byte blocks shrinking, including outside the new partition", () => {
  for (const offset of [0x290000, 0x3dffff, 0x3e0000, 0x3effff]) {
    const changed = Buffer.from(original);
    changed[offset] = 0;
    assert.throws(() => rehearse(changed, changed, candidate), /SPIFFS/);
  }
});

test("detect partial table writes, collateral changes and an already migrated image", () => {
  const migrated = Buffer.from(original);
  candidate.copy(migrated, 0x8000);
  verifyTransition(original, migrated, candidate);
  assert.throws(() => rehearse(migrated, migrated, candidate), /installed table/);
  for (const count of [0, 32, 160, 224, 240]) {
    const partial = Buffer.from(original);
    partial.fill(0xff, 0x8000, 0x9000);
    candidate.copy(partial, 0x8000, 0, count);
    assert.throws(() => verifyTransition(original, partial, candidate), /readback/);
  }
  for (const offset of [0x1000, 0x8fff, 0x9000, 0xe000, 0x10000, 0x150000, 0x3e0000, 0x3fffff]) {
    const changed = Buffer.from(migrated);
    changed[offset] ^= 1;
    assert.throws(() => verifyTransition(original, changed, candidate), /readback/);
  }
});
