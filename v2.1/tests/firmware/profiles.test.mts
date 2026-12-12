import assert from "node:assert/strict";
import { spawnSync } from "node:child_process";
import { copyFileSync, mkdtempSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join, resolve } from "node:path";
import { test } from "node:test";

const config = resolve(import.meta.dirname, "../../firmware/include/app_config.h");
const expanded = ["D5_ENABLE_PED_OUTPUT", "D5_EXPANDED_PED"];
const profiles = [[], ["D5_ENABLE_PED_OUTPUT"], ["D5_LEGACY_COMPAT"],
  ["D5_ENABLE_PED_OUTPUT", "D5_LEGACY_COMPAT"], expanded, ["D5_INACTIVE_FALLBACK"]];

function compile(definitions: string[], local = "") {
  const dir = mkdtempSync(join(tmpdir(), "newhaven-config-"));
  try {
    copyFileSync(config, join(dir, "app_config.h"));
    if (local) writeFileSync(join(dir, "app_config_local.h"), local);
    const result = spawnSync("c++", ["-std=c++11", "-fsyntax-only", "-x", "c++",
      ...definitions.map(name => "-D" + name), "-"], {
      cwd: dir, encoding: "utf8", input: '#define HIGH 1\n#include "app_config.h"\n',
    });
    assert.ifError(result.error);
    return result;
  } finally {
    rmSync(dir, {recursive: true, force: true});
  }
}

test("supported profiles compile and the expanded profile requires standard PED", () => {
  for (const flags of profiles) {
    const result = compile(flags);
    assert.equal(result.status, 0, result.stderr);
  }
  for (const flags of [["D5_EXPANDED_PED"], [...expanded, "D5_LEGACY_COMPAT"]]) {
    assert.match(compile(flags).stderr, /Expanded service/);
  }
});

for (const obsolete of ["D5_RADIO_BENCH", "D5_BENCH_CONTACT"]) {
  test(obsolete + " cannot silently produce standard firmware", () => {
    for (const flags of profiles) {
      for (const result of [compile([...flags, obsolete]), compile(flags, "#define " + obsolete + "\n")]) {
        assert.notEqual(result.status, 0);
        assert.ok(result.stderr.includes(obsolete), result.stderr);
      }
    }
  });
}

test("isolated cooldown is configurable and physical timing remains fixed", () => {
  const header = "#define D5_EVO_RELAY_ACTIVE_LEVEL HIGH\n#define D5_EVO_COOLDOWN_MS 2500UL\n";
  assert.equal(compile([], header).status, 0);
  assert.match(compile(["D5_ENABLE_PED_OUTPUT"], header).stderr, /static assertion failed/);
});
