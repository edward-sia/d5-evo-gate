// Desktop integration. All identities and persisted records are disposable.
import { execFileSync } from "node:child_process";
import { existsSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join, resolve } from "node:path";
import { fileURLToPath } from "node:url";
import assert from "node:assert/strict";

import { continuity, renewFixture } from "./continuity.mts";
import { capacity } from "./capacity.mts";

process.umask(0o077);
const repo = fileURLToPath(new URL("../../", import.meta.url));
const source = join(repo, "src/access_v2");
const registry = join(repo, "lib/access_registry/src");
const bench = join(repo, "bench");
const tests = join(repo, "test/access_v2");
if (!process.env.MBED_DIR) throw new Error("Set MBED_DIR to a built 2.28 tree or an installed Mbed TLS 4.1 prefix");
const mbed = resolve(process.env.MBED_DIR);
const library = existsSync(join(mbed, "lib/libmbedtls.a")) ? "lib" : "library";
const openssl = process.env.OPENSSL_PREFIX ?? "/opt/homebrew/opt/openssl";
const vectors = JSON.parse(readFileSync(join(repo, "test/fixtures/access-v2/wire.json"), "utf8"));
function run(cwd: string, command: string, args: string[]) {
  execFileSync(command, args, { cwd, stdio: "inherit", timeout: 120000 });
}

function prepare(dir: string) {
  run(dir, process.execPath, [join(repo, "tools/access-v2/create-identity.mts")]);
  for (const name of ["owner", "tenant"]) {
    run(dir, "openssl", ["req", "-new", "-x509", "-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:P-256",
      "-noenc", "-subj", "/CN=" + name, "-addext", "basicConstraints=critical,CA:FALSE",
      "-keyout", name + ".key", "-out", name + ".pem"]);
    run(dir, "openssl", ["x509", "-in", name + ".pem", "-outform", "DER", "-out", name + ".cer"]);
    run(dir, "openssl", ["pkcs12", "-export", "-legacy", "-inkey", name + ".key", "-in", name + ".pem",
      "-passout", "pass:fixture", "-out", name + ".p12"]);
  }
  const header = Object.entries<string>(vectors)
    .filter(([name]) => !["requestQR", "label", "unit"].includes(name))
    .map(([name, value]) => "static const unsigned char " + name + "[] = {" + [...Buffer.from(value, "hex")].join(",") + "};");
  writeFileSync(join(dir, "vectors.h"), header.join("\n") + "\n");
  renewFixture(dir);
  for (const [file, binary, identity] of [
    ["protocol_test.cpp", "unit", ".gate-local/v2"],
    ["controller.cpp", "controller", ".gate-local/v2"],
    ["controller.cpp", "renewed-controller", "renewed"],
  ]) {
    run(dir, "c++", ["-std=c++17", "-Wall", "-Wextra", "-Werror", "-DD5_ACCESS_V2",
      "-I.", "-I" + identity, "-I" + source, "-I" + registry, "-I" + join(bench, "src"),
      "-I" + join(mbed, "include"), "-I" + join(openssl, "include"), join(tests, file),
      ...["protocol", "identity", "session", "local_setup"].map(name => join(source, name + ".cpp")),
      join(registry, "access_registry.cpp"), "-L" + join(mbed, library), "-L" + join(openssl, "lib"),
      "-lmbedtls", "-lmbedx509", "-lmbedcrypto", "-lcrypto", "-o", binary]);
  }
  run(dir, "./unit", []);
  run(dir, "c++", ["-std=c++17", "-Wall", "-Wextra", "-Werror", "-DD5_LEGACY_COMPAT",
    "-I" + source, "-I" + registry, "-I" + join(openssl, "include"),
    join(tests, "legacy_test.cpp"), join(source, "legacy.cpp"),
    "-L" + join(openssl, "lib"), "-lcrypto", "-o", "legacy-test"]);
  run(dir, "./legacy-test", []);
  run(dir, "c++", ["-std=c++17", "-Wall", "-Wextra", "-Werror", "-I" + source,
    join(tests, "pulse_monitor_test.cpp"), "-o", "pulse-monitor-test"]);
  run(dir, "./pulse-monitor-test", []);
}

const dir = mkdtempSync(join(tmpdir(), "d5-access-"));
try {
  prepare(dir);
  capacity(dir);
  const android = join(repo, "android-app/access");
  const base = join(android, "src/main/java/com/newhaven/gate");
  run(dir, "javac", ["-d", ".", join(base, "AccessProtocol.java"), join(base, "AccessTLS.java"),
    join(android, "host/ControllerTrial.java")]);
  run(dir, "swiftc", [join(bench, "iphone/GateTLS.swift"), join(bench, "iphone/PhoneIdentity.swift"),
    join(repo, "ios-app/V2/AccessProtocol.swift"), join(repo, "ios-app/D5EvoBleGateTests/HostProbe.swift"),
    "-o", "apple"]);
  const clients = {
    Android: (step: string) => run(dir, "java", ["-cp", ".", "com.newhaven.gate.ControllerTrial", step]),
    iPhone: (step: string) => run(dir, "./apple", [step]),
  };
  for (const [ownerName, owner] of Object.entries(clients)) {
    for (const [tenantName, tenant] of Object.entries(clients)) {
      tenant("share");
      owner("grant");
      owner("legacyOn");
      tenant("legacyDenied");
      owner("legacyOff");
      tenant("ped");
      owner("disable");
      tenant("disabled");
      owner("enable");
      tenant("ped");
      owner("revoke");
      tenant("deny");
      // Reuse the same saved QR. Only a new owner grant restores access.
      owner("grant");
      tenant("ped");
      owner("revoke");
      tenant("deny");
      assert.equal(readFileSync(join(dir, "pulses"), "utf8"), "PED\n".repeat(3));
      console.log(ownerName, "owner /", tenantName, "tenant passed, three deliberate simulated PED requests");
      rmSync(join(dir, "state"), { recursive: true });
      rmSync(join(dir, "pulses"));
    }
  }
  continuity(dir, clients.Android, clients.iPhone);
} finally {
  rmSync(dir, { recursive: true, force: true });
}
