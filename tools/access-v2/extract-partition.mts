// Use Espressif's IDF 6.1.1 parser on an offline, unencrypted gate_access
// image. Require a single unambiguous current value for each of the six keys.
import { execFileSync } from "node:child_process";
import { mkdirSync, statSync, writeFileSync } from "node:fs";
import { join } from "node:path";
import { createHash } from "node:crypto";

type CRC = { original: number; computed: number; data_original: number; data_computed: number };
type Entry = {
  key: string;
  state: string;
  raw: string;
  children: Entry[];
  metadata: { namespace: number; type: string; chunk_index: number; crc: CRC };
  data: { value: number; size: number; chunk_start: number; chunk_count: number };
};
type Page = { header: { status: string; crc: CRC; page_index: number }; entries: Entry[] };
function check(ok: boolean): asserts ok {
  if (!ok) throw new Error("Unexpected or ambiguous NVS image");
}
export function extractPartition(image: string, parser: string) {
  check(statSync(image).size === 65536);
  const data = execFileSync(process.env.IDF_PYTHON ?? "python3", [parser, image, "-f", "json"], {
    encoding: "utf8",
    maxBuffer: 8 * 1024 * 1024,
    stdio: ["ignore", "pipe", "pipe"],
  });
  const pages: Page[] = JSON.parse(data).pages;
  check(pages.length === 16);
  const entries: Entry[] = [];
  const indexes = new Set<number>();
  for (const { header, entries: rows } of pages) {
    if (header.status === "Empty") {
      check(rows.every((e) => e.state === "Empty"));
      continue;
    }
    check(["Active", "Full"].includes(header.status) && header.crc.original === header.crc.computed);
    check(!indexes.has(header.page_index));
    indexes.add(header.page_index);
    for (const e of rows) {
      if (e.state === "Empty" || e.state === "Erased") continue;
      check(e.state === "Written" && e.metadata.crc.original === e.metadata.crc.computed);
      entries.push(e);
    }
  }
  const ns = entries.filter((e) => e.metadata.namespace === 0);
  check(ns.length === 1 && ns[0].key === "access" && ns[0].metadata.type === "uint8_t");
  const keys = ["primary", "mirror", "seal", "ped_primary", "ped_mirror", "ped_seal"];
  const blobs = entries.filter((e) => e.metadata.namespace !== 0);
  check(
    blobs.every(
      (e) =>
        e.metadata.namespace === ns[0].data.value &&
        keys.includes(e.key) &&
        ["blob_index", "blob_data"].includes(e.metadata.type),
    ),
  );
  const records: Record<string, Buffer> = {};
  for (const key of keys) {
    const index = blobs.filter((e) => e.key === key && e.metadata.type === "blob_index");
    check(index.length === 1);
    const { chunk_count, chunk_start, size } = index[0].data;
    const chunks = blobs
      .filter((e) => e.key === key && e.metadata.type === "blob_data")
      .sort((a, b) => a.metadata.chunk_index - b.metadata.chunk_index);
    check(chunks.length === chunk_count && chunk_count > 0);
    records[key] = Buffer.concat(
      chunks.map((e, i) => {
        check(
          e.metadata.chunk_index === chunk_start + i &&
            e.metadata.crc.data_original === e.metadata.crc.data_computed,
        );
        check(e.children.every((c) => c.state === "Written"));
        const bytes = Buffer.concat(e.children.map((c) => Buffer.from(c.raw, "base64")));
        check(e.data.size <= bytes.length);
        return bytes.subarray(0, e.data.size);
      }),
    );
    check(records[key].length === size);
  }
  for (const prefix of ["", "ped_"]) {
    const primary = records[prefix + "primary"];
    check(primary.equals(records[prefix + "mirror"]));
    check(
      createHash("sha256")
        .update(primary)
        .digest()
        .equals(records[prefix + "seal"]),
    );
  }
  return records;
}
if (import.meta.main) {
  process.umask(0o077);
  try {
    if (process.argv.length !== 5) throw new Error();
    const [parser, image, out] = process.argv.slice(2);
    const records = extractPartition(image, parser);
    mkdirSync(out, { mode: 0o700 });
    for (const [key, bytes] of Object.entries(records))
      writeFileSync(join(out, key + ".bin"), bytes, { flag: "wx", mode: 0o600 });
    console.log("Extracted six matching, sealed records. Verify provenance separately.");
  } catch {
    console.error("Extraction stopped. Check the IDF parser, partition integrity and new output path.");
    process.exitCode = 1;
  }
}
