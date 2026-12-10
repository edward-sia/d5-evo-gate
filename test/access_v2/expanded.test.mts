import assert from "node:assert/strict";
import test from "node:test";
import {
  checkRetry,
  transition,
  checkRecords,
  matchReads,
  verify,
} from "../../tools/access-v2/expanded.mts";

const ff = (n: number) => Buffer.alloc(n, 255);
const old = ff(0x400000),
  next = Buffer.alloc(3072, 42);
old[0x150000] = 0xe9;
old[0xf000] = 2;
old[0x3e0010] = 77;
const bench = Buffer.from([0xe9, 1]),
  normal = Buffer.from([0xe9, 2]);
const step = (b: Buffer, action: string) => transition(old, b, next, bench, normal, action);
test("fallback before relocation, erase old bytes, select bench then normal", () => {
  let b = Buffer.from(old) as Buffer;
  assert.throws(() => step(b, "layout"));
  for (const action of [
    "park",
    "layout",
    "clear",
    "bench",
    "select-bench",
    "park",
    "normal",
    "select-normal",
  ]) {
    const s = step(b, action);
    const after = Buffer.from(b);
    s.bytes.copy(after, s.offset);
    verify(s, after);
    assert.deepEqual(after.subarray(0x3e0000), old.subarray(0x3e0000));
    after[0x3e0010] ^= 1;
    assert.throws(() => verify(s, after));
    after[0x3e0010] ^= 1;
    b = after;
  }
  assert.equal(b[0xf000], 2);
  assert.deepEqual(b.subarray(0x150000, 0x1f0000), ff(0xa0000));
  assert.deepEqual(b.subarray(0x1f0000, 0x1f0002), normal);
  assert.equal(b[0x1f0002], 255);
});
test("reject unexpected source, occupied filesystem, partial updates and mismatched reads", () => {
  for (const i of [0x1000, 0x8000, 0xe000, 0xf000, 0x10000, 0x150000, 0x290000, 0x3d0000]) {
    const bad = Buffer.from(old);
    bad[i] ^= 1;
    assert.throws(() => step(bad, "park"));
    assert.throws(() => matchReads(old, bad));
  }
  assert.throws(() => matchReads(ff(1), ff(1)));
  const parked = Buffer.from(old);
  parked.fill(255, 0xf000, 0x10000);
  assert.throws(() => step(parked, "select-normal"));
  assert.throws(() => step(parked, "bench"));
  const changed = Buffer.from(parked);
  next.copy(changed, 0x8000);
  assert.throws(() => step(changed, "select-bench"));
  assert.throws(() => step(changed, "normal"));
  changed.fill(255, 0x150000, 0x3d0000);
  const recovery = step(changed, "normal");
  assert.equal(recovery.offset, 0x1f0000);
  assert.throws(() => transition(old, changed, next, bench, ff(0x1e0001), "normal"));
});
test("only matching wire-era authority with legacy Off or Retired", () => {
  const id = Buffer.alloc(32, 3);
  const a = Buffer.concat([Buffer.from("D5R\x02"), id, Buffer.from([0, 0, 0, 1, 0])]);
  const p = Buffer.concat([Buffer.from("D5P\x02"), id]);
  checkRecords(a, p, id);
  a[40] = 2;
  checkRecords(a, p, id);
  for (const n of [1, 3]) {
    a[40] = n;
    assert.throws(() => checkRecords(a, p, id));
  }
  a[40] = 0;
  assert.throws(() => checkRecords(a, p, ff(32)));
  p[3] = 1;
  assert.throws(() => checkRecords(a, p, id));
});

test("interrupted writes are retryable only within the planned range", () => {
  const stage = step(old, "park"),
    partial = Buffer.from(old);
  partial.fill(255, 0xf000, 0xf010);
  checkRetry(stage, old, partial);
  partial[0x3e0011] ^= 1;
  assert.throws(() => checkRetry(stage, old, partial));
  assert.throws(() => checkRetry({ ...stage, bytes: Buffer.alloc(4096) }, old, old));
  assert.throws(() => checkRetry({ ...stage, offset: 0x3e0000 }, old, old));
});

test("replace only the exact previous isolated trial while parked", () => {
  const previous = Buffer.from([233, 9, 8, 7]);
  const b = Buffer.from(old);
  b.fill(255, 0xf000, 0x10000);
  next.copy(b, 0x8000);
  b.fill(255, 0x150000, 0x3d0000);
  previous.copy(b, 0x1f0000);
  assert.throws(() => step(b, "bench"));
  const change = transition(old, b, next, bench, normal, "bench", previous);
  assert.equal(change.offset, 0x1f0000);
  assert.deepEqual(change.bytes.subarray(0, 4), Buffer.from([233, 1, 255, 255]));
  assert.throws(() => transition(old, b, next, bench, normal, "select-bench", previous));
  b[0x1fffff] = 0;
  assert.throws(() => transition(old, b, next, bench, normal, "bench", previous));
  b[0x1fffff] = 255;
  b[0xf000] = 2;
  assert.throws(() => transition(old, b, next, bench, normal, "bench", previous));
});
