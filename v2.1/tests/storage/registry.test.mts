import { registrySources } from "./registry-sources.mts";
import { execFileSync } from "node:child_process";
import { mkdirSync, mkdtempSync, readFileSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import { join, resolve } from "node:path";
import assert from "node:assert/strict";
import { after, test } from "node:test";

const work = mkdtempSync(join(tmpdir(), "newhaven-registry-"));
after(() => rmSync(work, {recursive: true, force: true}));
const tests = import.meta.dirname;
const lib = resolve(tests, "../../firmware/lib/gate_access/src");
const openssl = process.env.OPENSSL_PREFIX ?? "/opt/homebrew/opt/openssl";
const baseline = process.env.BASELINE_DIR;
const compile = (...args: string[]) => execFileSync("c++", [
  "-Wall", "-Wextra", "-Werror", ...args,
], {cwd: work, stdio: "inherit"});

test("NVS adapter rejects ambiguous layouts and handles read, init and commit failures", () => {
  compile("-std=c++17", "-DESP_PLATFORM", "-I" + lib, "-I" + join(tests, "nvs"),
    join(tests, "nvs/main.cpp"), join(lib, "infrastructure/nvs_store.cpp"), "-o", "adapter");
  execFileSync("./adapter", [], {cwd: work});
});

test("durable records survive reboot and match the original writer when BASELINE_DIR is set", () => {
  compile("-std=c++11", "-I" + lib, "-I" + join(openssl, "include"), join(tests, "registry_roundtrip.cpp"),
    ...registrySources, "-L" + join(openssl, "lib"), "-lcrypto", "-o", "current");
  if (baseline) {
    const original = resolve(baseline, "lib/access_registry/src");
    compile("-std=c++17", "-I" + original, "-I" + join(openssl, "include"),
      join(tests, "registry_roundtrip.cpp"), join(original, "access_registry.cpp"),
      "-L" + join(openssl, "lib"), "-lcrypto", "-o", "original");
  }
  for (const scenario of ["lifecycle", "full"]) {
    const run = (binary: string, dir: string, mode: string) =>
      execFileSync("./" + binary, [dir, mode, scenario], {cwd: work, stdio: "inherit"});
    const current = join(work, scenario);
    mkdirSync(current);
    run("current", current, "write");
    run("current", current, "read");
    if (scenario === "full") assert.equal(readFileSync(join(current, "0")).length, 16749);
    if (!baseline) continue;
    const original = join(work, scenario + "-original");
    mkdirSync(original);
    run("original", original, "write");
    run("current", original, "read");
    run("original", current, "read");
    for (const name of ["writes", "0", "1", "2", "3", "4", "5"]) {
      assert.ok(readFileSync(join(current, name)).equals(readFileSync(join(original, name))), scenario + " " + name);
    }
  }
});
