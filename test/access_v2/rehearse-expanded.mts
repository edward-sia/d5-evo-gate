// Run from the repository root with an authenticated historical reference.
// All simulated device reads and patches stay in a private temporary folder.
process.umask(0o077);
import { readFileSync as read, writeFileSync as write, mkdtempSync, rmSync } from "node:fs";
import { execFileSync as run } from "node:child_process";
import assert from "node:assert/strict";
const [ref, build, id] = process.argv.slice(2);
const dir = mkdtempSync("/private/tmp/nh-rehearse-");
const runCLI = (...args: string[]) =>
  run(process.execPath, ["tools/access-v2/expanded.mts", ...args], { stdio: "pipe" });
try {
  let b = read(ref);
  process.env.INITIAL_READ = ref;
  let i = 0;
  for (const step of [
    "park",
    "layout",
    "clear",
    "bench",
    "select-bench",
    "park",
    "normal",
    "select-normal",
    "park",
    "select-normal",
  ]) {
    let f = dir + "/" + ++i,
      a = f + "-1",
      z = f + "-2";
    write(a, b);
    write(z, b);
    runCLI(step, ref, build, id, a, z, f);
    const stage = JSON.parse(read(f + "/stage.json", "utf8")),
      payload = read(f + "/sector-data.bin");
    assert.equal(stage.length, payload.length);
    payload.copy(b, stage.offset, 0, Math.ceil(payload.length / 2));
    write(f + "-partial", b);
    write(z, b);
    runCLI("check-retry", f, a, z, f + "-partial");
    payload.copy(b, stage.offset);
    write(z, b);
    runCLI("verify", f, z);
    assert(b.subarray(0x3e0000).equals(read(ref).subarray(0x3e0000)));
    console.log(step, "verified with interruption");
  }
} finally {
  rmSync(dir, { recursive: true, force: true });
}
