// Convert one operator-selected, literal Xcode setting into private firmware
// input. This is source encoding only. Protect the header like the original.
import { readFileSync, writeFileSync } from "node:fs";

export function configure(source: string, destination: string) {
  const lines = readFileSync(source, "utf8").split(/\r?\n/).map(s => s.trim())
    .filter(s => s && !s.startsWith("//"));
  const match = lines.length === 1 && /^D5EVO_AUTH_PIN\s*=\s*(.+)$/.exec(lines[0]);
  if (!match) throw new Error("Expected one literal D5EVO_AUTH_PIN setting");
  const value = match[1].trim();
  if (!value || value === "CHANGE-ME" || /[\x00-\x1f\x7f$"'\\]|\/\//.test(value) ||
      Buffer.byteLength(value) > 128) throw new Error("Unsupported or empty setting");
  const bytes = Array.from(Buffer.from(value), b => "\\x" + b.toString(16).padStart(2,"0")).join("");
  writeFileSync(destination, '#define D5_LEGACY_PHRASE "' + bytes + '"\n', {flag:"wx", mode:0o600});
}

if (import.meta.main) {
  try {
    if (process.argv.length !== 4) throw new Error();
    configure(process.argv[2], process.argv[3]);
    console.log("Private compatibility header created");
  } catch {
    console.error("Use a literal local xcconfig and a new private legacy_config.h path");
    process.exitCode = 1;
  }
}

