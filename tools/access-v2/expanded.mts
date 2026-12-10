// Offline only. Produce one bounded sector change and a full readback digest.
// Never write a serial port or construct a whole-flash restore image.
import { createHash, X509Certificate } from "node:crypto";
import { execFileSync } from "node:child_process";
import {
  mkdirSync,
  mkdtempSync,
  readFileSync as read,
  rmSync,
  statSync,
  writeFileSync,
} from "node:fs";
import { join, resolve } from "node:path";
import { tmpdir } from "node:os";
import { extractPartition } from "./extract-partition.mts";

const flash = 0x400000,
  oldApp = 0x150000,
  app = 0x1f0000,
  end = 0x3d0000;
const sha = (b: Buffer) => createHash("sha256").update(b).digest("hex");
const oldTable = "92210fffc0e3999f63192a63555ccb1b990f47d8dfb2cd3827f89776b4bbc8a2";
const newTable = "ee1b71068a60b89d2894b4e87fa9e33af83dee81ef365890c79006e24748e29b";
const erased = (n: number) => Buffer.alloc(n, 255);
function requireThat(ok: boolean, why: string): asserts ok {
  if (!ok) throw new Error(why);
}

export function matchReads(a: Buffer, b: Buffer) {
  requireThat(a.length === flash && a.equals(b), "Need matching complete 4 MiB reads");
}
export function checkRecords(a: Buffer, p: Buffer, id: Buffer) {
  requireThat(
    id.length === 32 &&
      a.subarray(0, 4).equals(Buffer.from("D5R\x02")) &&
      p.subarray(0, 4).equals(Buffer.from("D5P\x02")) &&
      a.subarray(4, 36).equals(id) &&
      p.subarray(4, 36).equals(id),
    "Wrong identity or schema",
  );
  requireThat(a[40] === 0 || a[40] === 2, "Turn Legacy off and confirm before migration");
}

export function transition(
  ref: Buffer,
  b: Buffer,
  table: Buffer,
  bench: Buffer,
  normal: Buffer,
  action: string,
  previousTrial?: Buffer,
) {
  requireThat(
    ref.length === flash && b.length === flash && table.length === 3072,
    "Unexpected geometry",
  );
  const same = (start: number, stop: number) =>
    b.subarray(start, stop).equals(ref.subarray(start, stop));
  const empty = (start: number, stop: number) => b.subarray(start, stop).every((x) => x === 255);
  requireThat(
    same(0, 0x8000) && same(0x8c00, 0x9000) && same(0xe000, 0xf000) && same(0x10000, oldApp),
    "Unexpected bootloader, table padding, first selector or fallback",
  );
  const active = same(0xf000, 0x10000),
    parked = empty(0xf000, 0x10000);
  requireThat(active !== parked, "Unexpected boot selection");
  const old = same(0x8000, 0x8c00),
    expanded = b.subarray(0x8000, 0x8c00).equals(table);
  requireThat(old !== expanded && empty(end, 0x3e0000), "Unknown layout or occupied filesystem");
  const original = same(oldApp, 0x290000) && empty(0x290000, end);
  const clear = empty(oldApp, app);
  const installed = (image: Buffer) =>
    clear && b.subarray(app, app + image.length).equals(image) && empty(app + image.length, end);
  for (const image of [bench, normal])
    requireThat(
      image.length > 0 && image.length <= end - app && image[0] === 233,
      "Invalid application size or magic",
    );
  requireThat(!bench.equals(normal), "Identical trial and service images");
  const trial = installed(bench),
    service = installed(normal);
  function change(offset: number, bytes: Buffer) {
    const result = Buffer.from(b);
    bytes.copy(result, offset);
    return { action, offset, bytes, before: sha(b), after: sha(result), payload: sha(bytes) };
  }
  if (action === "park" && active && ((old && original) || (expanded && (trial || service))))
    return change(0xf000, erased(4096));
  requireThat(parked, "Select and verify inactive fallback first");
  if (action === "layout" && old && original)
    return change(0x8000, Buffer.concat([table, b.subarray(0x8c00, 0x9000)]));
  requireThat(expanded, "Expected expanded layout");
  if (action === "clear" && original) return change(oldApp, erased(end - oldApp));
  // A replacement may overwrite only the exact, padded previous trial.
  // The previous image never qualifies the new one for boot selection.
  const replacing =
    action === "bench" &&
    previousTrial !== undefined &&
    previousTrial.length > 0 &&
    previousTrial.length <= end - app &&
    previousTrial[0] === 233 &&
    installed(previousTrial);
  if (
    (action === "bench" || action === "normal") &&
    clear &&
    (empty(app, end) || trial || service || replacing)
  ) {
    const slot = erased(end - app);
    (action === "bench" ? bench : normal).copy(slot);
    return change(app, slot);
  }
  if ((action === "select-bench" && trial) || (action === "select-normal" && service))
    return change(0xf000, ref.subarray(0xf000, 0x10000));
  throw new Error("Unexpected stage or partial image. Stay isolated and inspect current bytes");
}

export function verify(stage: { after: string }, actual: Buffer) {
  requireThat(
    actual.length === flash && sha(actual) === stage.after,
    "Full readback mismatch. Stop before boot",
  );
}

function validateRegistry(b: Buffer, id: Buffer) {
  const dir = mkdtempSync(join(tmpdir(), "nh-registry-"));
  try {
    const file = join(dir, "registry.bin");
    writeFileSync(file, b.subarray(0x3e0000, 0x3f0000));
    const records = extractPartition(file, process.env.NVS_TOOL!);
    checkRecords(records.primary, records.ped_primary, id);
    const recovery = read(process.env.RECOVERY_FILE!, "utf8").trim();
    requireThat(
      /^[0-9a-f]{64}$/.test(recovery) &&
        sha(Buffer.from(recovery, "hex")) === records.primary.subarray(41, 73).toString("hex"),
      "Recovery file does not match this authority",
    );
    for (const [k, v] of Object.entries(records)) writeFileSync(join(dir, k + ".bin"), v);
    process.stdout.write(
      execFileSync(resolve(process.env.REGISTRY_CHECK!), [], { cwd: dir, input: id }),
    );
  } finally {
    rmSync(dir, { recursive: true, force: true });
  }
}

function inputs(reference: string, build: string, identity: string) {
  // Operator verifies the archived reference against its original private manifest.
  const ref = read(reference);
  requireThat(
    sha(ref) === process.env.REFERENCE_SHA256,
    "Check reference against the private installation manifest",
  );
  const selector = (seq: string) =>
    Buffer.concat([
      Buffer.from(seq.slice(0, 8), "hex"),
      erased(24),
      Buffer.from(seq.slice(8), "hex"),
      erased(4096 - 32),
    ]);
  requireThat(
    ref.length === flash &&
      sha(ref.subarray(0x8000, 0x8c00)) === oldTable &&
      ref.subarray(0xe000, 0xf000).equals(selector("010000009a984347")) &&
      ref.subarray(0xf000, 0x10000).equals(selector("020000007437f655")) &&
      ref[0x10000] === 233 &&
      ref[oldApp] === 233,
    "Wrong reference layout or selector pair",
  );
  const table = read(join(build, "expanded-radio", "partitions.bin"));
  requireThat(
    sha(table) === newTable && table.equals(read(join(build, "expanded-ped", "partitions.bin"))),
    "Wrong build table",
  );
  const cert = read(join(identity, "gate.der"));
  const id = createHash("sha256")
    .update(new X509Certificate(cert).publicKey.export({ type: "spki", format: "der" }))
    .digest();
  requireThat(
    id.toString("hex") === read(join(identity, "pin.hex"), "utf8").trim() &&
      ref.subarray(oldApp, 0x290000).includes(cert),
    "Reference identity mismatch",
  );
  const image = (name: string, tag: string, forbidden: string) => {
    const file = join(build, name, "firmware.bin"),
      bytes = read(file);
    const info = execFileSync(
      process.env.IDF_PYTHON ?? "python3",
      ["-m", "esptool", "--chip", "esp32", "image-info", file],
      { encoding: "utf8" },
    );
    requireThat(
      /Checksum: .*\(valid\)/.test(info) &&
        /Validation hash: .*\(valid\)/.test(info) &&
        bytes.includes(cert) &&
        bytes.includes(tag) &&
        !bytes.includes(forbidden) &&
        !bytes.includes("D5-EVO-AUTH-V1|"),
      "Unexpected build, integrity, identity or legacy service",
    );
    return bytes;
  };
  const radio = "Newhaven expanded read-only radio",
    ped = "Newhaven expanded standard PED";
  return {
    ref,
    table,
    id,
    bench: image("expanded-radio", radio, ped),
    normal: image("expanded-ped", ped, radio),
  };
}

// Given a previously reviewed stage, allow repeating exactly that change
// only when all bytes outside its erase range still match the pre-write read.
export function checkRetry(stage: ReturnType<typeof transition>, before: Buffer, current: Buffer) {
  const { offset, bytes } = stage;
  requireThat(
    sha(before) === stage.before &&
      sha(bytes) === stage.payload &&
      before.length === flash &&
      current.length === flash &&
      Number.isSafeInteger(offset) &&
      offset >= 0 &&
      offset % 4096 === 0 &&
      bytes.length > 0 &&
      bytes.length % 4096 === 0 &&
      offset + bytes.length <= flash,
    "Wrong stage, payload or original read",
  );
  const repaired = Buffer.from(current);
  bytes.copy(repaired, offset);
  verify(stage, repaired);
}

function main(args: string[]) {
  process.umask(0o077);
  if (args[0] === "check-retry" && args.length === 5) {
    const [, folder, original, first, second] = args;
    const current = read(first);
    const a = statSync(first),
      b = statSync(second);
    requireThat(a.dev !== b.dev || a.ino !== b.ino, "Need independent reads");
    matchReads(current, read(second));
    checkRetry(
      {
        ...JSON.parse(read(join(folder, "stage.json"), "utf8")),
        bytes: read(join(folder, "sector-data.bin")),
      },
      read(original),
      current,
    );
    console.log("Same reviewed payload would restore the planned digest. No write performed.");
    return;
  }
  if (args[0] === "verify" && args.length === 3) {
    verify(JSON.parse(read(join(args[1], "stage.json"), "utf8")), read(args[2]));
    console.log("Full pre-boot readback matches");
    return;
  }
  const [action, reference, build, identity, first, second, out] = args;
  requireThat(
    action === "rehearse" ? args.length === 4 : args.length === 7,
    "Expected rehearse REF BUILD PUBLIC or ACTION REF BUILD PUBLIC READ1 READ2 NEW_PRIVATE_DIR",
  );
  const { ref, table, id, bench, normal } = inputs(reference, build, identity);
  if (action === "rehearse") {
    const b = Buffer.from(ref);
    validateRegistry(b, id);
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
      const stage = transition(ref, b, table, bench, normal, step);
      stage.bytes.copy(b, stage.offset);
      verify(stage, b);
      requireThat(b.subarray(0x3e0000).equals(ref.subarray(0x3e0000)), "Protected data changed");
    }
    console.log(
      "Offline rehearsal passed, including return to inactive and standard. No device access.",
    );
    return;
  }
  const a = statSync(first),
    z = statSync(second);
  requireThat(a.dev !== z.dev || a.ino !== z.ino, "Provide independent reads");
  const b = read(first);
  matchReads(b, read(second));
  // Preserve the initial, current authority across resets and radio trials.
  // NVS page maintenance may alter bytes. Stop for review rather than guessing.
  const initial = read(process.env.INITIAL_READ!);
  requireThat(
    initial.length === flash &&
      initial.subarray(0x3e0000, 0x3f0000).equals(b.subarray(0x3e0000, 0x3f0000)),
    "Registry differs from the start of this maintenance window",
  );
  transition(ref, initial, table, bench, normal, "park");
  requireThat(
    initial.subarray(0x8000, 0x8c00).equals(ref.subarray(0x8000, 0x8c00)),
    "Expected initial old layout",
  );
  validateRegistry(b, id);
  const previous =
    action === "bench" && process.env.PREVIOUS_RADIO_BUILD
      ? inputs(reference, process.env.PREVIOUS_RADIO_BUILD, identity).bench
      : undefined;
  const { bytes, ...stage } = transition(ref, b, table, bench, normal, action, previous);
  mkdirSync(out, { mode: 0o700 });
  writeFileSync(join(out, "sector-data.bin"), bytes, { flag: "wx" });
  writeFileSync(
    join(out, "stage.json"),
    JSON.stringify({ ...stage, length: bytes.length }, null, 2) + "\n",
    { flag: "wx" },
  );
  console.log(
    "Offline stage only",
    action,
    "offset 0x" + stage.offset.toString(16),
    "bytes",
    bytes.length,
  );
}
if (import.meta.main) main(process.argv.slice(2));
