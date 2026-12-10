// Offline inventory only. Checks dates, never trust, installation or profile provenance.
import { X509Certificate } from "node:crypto";
import { readFileSync } from "node:fs";
import { parseArgs } from "node:util";

const day = 86400000;
const leads = [60, 30, 7];
const iso = (ms: number) => new Date(ms).toISOString();
function utc(value: string) {
  const ms = Date.parse(value);
  if (value !== iso(ms) && value !== iso(ms).replace(".000Z", "Z")) throw new Error();
  return ms;
}
function certificate(path: string) {
  const bytes = readFileSync(path);
  const cert = new X509Certificate(bytes);
  // Reject trailing bytes, extra certificates, private keys and non-certificate PEM blocks.
  if (!bytes.equals(cert.raw) && bytes.toString().replaceAll(/\s/g, "") !== cert.toString().replaceAll(/\s/g, ""))
    throw new Error();
  return cert;
}
function inventory() {
  const { values, tokens } = parseArgs({
    options: {
      at: { type: "string" }, cert: { type: "string", multiple: true },
      deadline: { type: "string", multiple: true },
    }, tokens: true,
  });
  if (tokens.filter(t => t.kind === "option" && t.name === "at").length > 1) throw new Error();
  const now = values.at === undefined ? Date.now() : utc(values.at);
  const rows = new Map<string, { start?: number, end: number }>();
  for (const kind of ["cert", "deadline"] as const) {
    for (const input of values[kind] ?? []) {
      const match = /^([a-zA-Z0-9_.-]{1,64})=(.+)$/.exec(input);
      if (!match || rows.has(match[1])) throw new Error();
      const [, label, value] = match;
      if (kind === "deadline") rows.set(label, { end: utc(value) });
      else {
        const cert = certificate(value);
        rows.set(label, { start: +cert.validFromDate, end: +cert.validToDate });
      }
    }
  }
  if (!rows.size) throw new Error();
  console.log("Supplied dates only, earliest expiry first. As of", iso(now));
  for (const [label, { start, end }] of [...rows].sort((a, b) => a[1].end - b[1].end)) {
    const due = leads.findLast(days => now >= end - days * day);
    const status = now >= end ? "EXPIRED" : start !== undefined && now < start ? "FUTURE" :
      due ? "DUE-" + due : "OK";
    if (status !== "OK") process.exitCode = 2;
    console.log(label, status, "expires", iso(end), start === undefined ? "(manual)" : "starts " + iso(start));
    console.log("  reminders", leads.map(days => days + "d " + iso(end - days * day)).join("  "));
  }
}
try {
  inventory();
} catch {
  console.error("Invalid inventory. Supply unique LABELs, single DER/PEM certificates and UTC timestamps (YYYY-MM-DDTHH:mm:ssZ).");
  console.error("Usage: expiry.mts [--at UTC] [--cert LABEL=FILE]... [--deadline LABEL=UTC]...");
  process.exitCode = 1;
}
