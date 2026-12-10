import { test } from "node:test";
import assert from "node:assert/strict";
import { mkdtempSync, readFileSync, rmSync, statSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { configure } from "../../tools/access-v2/legacy-config.mts";

test("private build input is explicit, bounded and never overwritten", () => {
  const dir = mkdtempSync(join(tmpdir(), "d5-legacy-"));
  const src = join(dir, "settings.xcconfig"), dst = join(dir, "legacy_config.h");
  try {
    for (const invalid of ["", "CHANGE-ME", "$(OTHER)", "a//comment", "x".repeat(129), "x\nD5EVO_AUTH_PIN = y"]) {
      writeFileSync(src, "D5EVO_AUTH_PIN = " + invalid);
      assert.throws(() => configure(src, dst));
    }
    writeFileSync(src, "// local only\nD5EVO_AUTH_PIN = test value\n");
    configure(src, dst);
    assert.equal(statSync(dst).mode & 0o077, 0);
    assert.equal(readFileSync(dst,"utf8"), '#define D5_LEGACY_PHRASE "\\x74\\x65\\x73\\x74\\x20\\x76\\x61\\x6c\\x75\\x65"\n');
    assert.throws(() => configure(src, dst));
  } finally { rmSync(dir, {recursive:true, force:true}); }
});

