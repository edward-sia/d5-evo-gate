// Offline rehearsal for this pilot only. No serial access or writable flash image.
import { execFileSync } from "node:child_process";
import { createHash } from "node:crypto";
import { readFileSync, statSync } from "node:fs";
import { fileURLToPath } from "node:url";

const flashSize = 0x400000;
const tableStart = 0x8000;
const tableEnd = 0x8c00;
const sectorEnd = 0x9000;
const csvPath = fileURLToPath(new URL("./gate-access.csv", import.meta.url));

// Exact reviewed tables, including labels, flags, offsets, padding and ESP-IDF MD5.
// A different board layout needs its own review before changing these digests.
const installedDigest = "148b959cbff1c38aa8e1d5c0ba9d612c54997b945e56a63f41223eef650653a1";
const candidateDigest = "92210fffc0e3999f63192a63555ccb1b990f47d8dfb2cd3827f89776b4bbc8a2";

function digest(bytes: Buffer) {
  return createHash("sha256").update(bytes).digest("hex");
}

export function compileTable(compiler: string, csv = csvPath): Buffer {
  return execFileSync("python3", [compiler, "--quiet", "--flash-size", "4MB", csv]);
}

export function verifyTransition(before: Buffer, after: Buffer, table: Buffer) {
  if (before.length !== flashSize || after.length !== flashSize ||
      !after.subarray(0, tableStart).equals(before.subarray(0, tableStart)) ||
      !after.subarray(tableStart, tableEnd).equals(table) ||
      !after.subarray(tableEnd).equals(before.subarray(tableEnd))) {
    throw new Error("Simulated readback differs from the intended table-only change");
  }
}

export function rehearse(first: Buffer, second: Buffer, table: Buffer) {
  if (first.length !== flashSize || second.length !== flashSize) throw new Error("Expected two 4 MiB images");
  if (!first.equals(second)) throw new Error("Backup images differ");
  if (digest(first.subarray(tableStart, tableEnd)) !== installedDigest) throw new Error("Unexpected installed table");
  if (digest(table) !== candidateDigest) throw new Error("Unexpected candidate table");
  if (first.subarray(0x290000, 0x3f0000).some(byte => byte !== 0xff)) {
    throw new Error("SPIFFS contains data. Stop and plan filesystem preservation.");
  }

  // Rehearse replacing the entire erase sector, preserving its final 1 KiB.
  const sector = Buffer.from(first.subarray(tableStart, sectorEnd));
  table.copy(sector);
  const simulated = Buffer.from(first);
  simulated.fill(0xff, tableStart, sectorEnd);
  sector.copy(simulated, tableStart);
  verifyTransition(first, simulated, table);

  // This inverse is valid only before any authority has been provisioned.
  second.copy(simulated, tableStart, tableStart, sectorEnd);
  if (!simulated.equals(first)) throw new Error("Original image reconstruction failed");
}

if (import.meta.main) {
  const [first, second] = process.argv.slice(2);
  const compiler = process.env.ESP_PARTITION_TOOL;
  if (!compiler || process.argv.length !== 4) {
    throw new Error("Set ESP_PARTITION_TOOL and pass two independent full-flash backup paths");
  }
  const a = statSync(first), b = statSync(second);
  if (!a.isFile() || !b.isFile() || a.size !== flashSize || b.size !== flashSize) {
    throw new Error("Expected two regular 4 MiB backup files");
  }
  if (a.dev === b.dev && a.ino === b.ino) throw new Error("Provide two distinct backup files");
  rehearse(readFileSync(first), readFileSync(second), compileTable(compiler));
  console.log("Offline only. Both backups match and SPIFFS is erased.");
  console.log("The candidate reserves 64 KiB for gate_access. Both app slots retain their offsets and sizes.");
  console.log("The simulated table change reversed exactly across all 4 MiB.");
}
