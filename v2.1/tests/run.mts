import { issuePhone } from "./protocol/issue-phone.mts";
import { registrySources } from "./storage/registry-sources.mts";
import { execFileSync } from "node:child_process";
import { copyFileSync, existsSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join, resolve } from "node:path";
import { fileURLToPath } from "node:url";
import assert from "node:assert/strict";

import { continuity, renewFixture } from "./compatibility/continuity.mts";
import { capacity } from "./compatibility/capacity.mts";

process.umask(0o077);
const repo = fileURLToPath(new URL("../", import.meta.url));
const source = join(repo, "firmware/src");
const registry = join(repo, "firmware/lib/gate_access/src");
const reference = process.env.BASELINE_DIR && resolve(process.env.BASELINE_DIR);
const tests = join(repo, "tests");
if (!process.env.MBED_DIR) throw new Error("Set MBED_DIR to a built 2.28 tree or an installed Mbed TLS 4.1 prefix");
const mbed = resolve(process.env.MBED_DIR);
const library = existsSync(join(mbed, "lib/libmbedtls.a")) ? "lib" : "library";
const openssl = process.env.OPENSSL_PREFIX ?? "/opt/homebrew/opt/openssl";
const vectors = JSON.parse(readFileSync(join(repo, "protocol/fixtures/wire.json"), "utf8"));
function run(cwd: string, command: string, args: string[]) {
  execFileSync(command, args, { cwd, stdio: "inherit", timeout: 120000 });
}

function prepare(dir: string) {
  run(dir, process.execPath, [join(repo, "tools/create-identity.mts")]);
  const apple = issuePhone(dir);
  writeFileSync(join(dir, "owner.cer"), apple.der);
  writeFileSync(join(dir, "owner.key"), apple.key);
  run(dir, "openssl", ["x509", "-inform", "DER", "-in", "owner.cer", "-out", "owner.pem"]);
  for (const name of ["owner", "tenant"]) {
    if (name === "tenant") {
      run(dir, "openssl", ["req", "-new", "-x509", "-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:P-256",
        "-noenc", "-subj", "/CN=" + name, "-addext", "basicConstraints=critical,CA:FALSE",
        "-keyout", name + ".key", "-out", name + ".pem"]);
      run(dir, "openssl", ["x509", "-in", name + ".pem", "-outform", "DER", "-out", name + ".cer"]);
    }
    run(dir, "openssl", ["pkcs12", "-export", "-legacy", "-inkey", name + ".key", "-in", name + ".pem",
      "-passout", "pass:fixture", "-out", name + ".p12"]);
  }
  const header = Object.entries<string>(vectors)
    .filter(([name]) => !["requestQR", "label", "unit"].includes(name))
    .map(([name, value]) => "static const unsigned char " + name + "[] = {" + [...Buffer.from(value, "hex")].join(",") + "};");
  writeFileSync(join(dir, "vectors.h"), header.join("\n") + "\n");
  renewFixture(dir);
}

function compileController(dir: string, output: string, identity: string, implementation?: string) {
  const src = implementation ? join(implementation, "src/access_v2") : source;
  const lib = implementation ? join(implementation, "lib/access_registry/src") : registry;
  const unit = output === "unit";
  const harness = implementation ? join(implementation, "test/access_v2/controller.cpp")
    : join(tests, unit ? "firmware/protocol_test.cpp" : "compatibility/controller.cpp");
  const modules = implementation
    ? ["protocol", "identity", "session", "local_setup"]
    : ["application/owner_setup", "protocol/setup_line", "protocol/protocol",
       "tls/identity", "tls/session", ...(unit ? [] : ["tls/tls_session"])];
  run(dir, "c++", ["-std=c++17", "-Wall", "-Wextra", "-Werror",
    "-I.", "-I" + identity, "-I" + src, "-I" + lib,
    ...(implementation ? ["-DD5_ACCESS_V2", "-I" + join(implementation, "bench/src")] : []),
    "-I" + join(mbed, "include"), "-I" + join(openssl, "include"), harness,
    ...(!implementation && !unit ? [join(tests, "compatibility/session_reset.cpp")] : []),
    ...modules.map(name => join(src, name + ".cpp")),
    ...(implementation ? [join(lib, "access_registry.cpp")] : registrySources),
    "-L" + join(mbed, library), "-L" + join(openssl, "lib"),
    "-lmbedtls", "-lmbedx509", "-lmbedcrypto", "-lssl", "-lcrypto", "-o", output]);
}

function controllerTests(dir: string) {
  compileController(dir, "unit", ".gate-local/v2");
  run(dir, "./unit", []);
  run(dir, "c++", ["-std=c++17", "-Wall", "-Wextra", "-Werror", "-DD5_LEGACY_COMPAT",
    "-I" + source, "-I" + registry, "-I" + join(openssl, "include"),
    join(tests, "firmware/legacy_test.cpp"), join(source, "legacy/legacy.cpp"),
    "-L" + join(openssl, "lib"), "-lcrypto", "-o", "legacy-test"]);
  run(dir, "./legacy-test", []);
  capacity(dir);
}

function compilePhones(dir: string, label: string, implementation?: string) {
  const android = implementation ? join(implementation, "android-app/access") : join(repo, "android/app");
  const java = join(android, "src/main/java");
  const entry = implementation ? "com.newhaven.gate.ControllerTrial" : "com.newhaven.gate.core.data.transport.ControllerTrial";
  run(dir, "javac", ["-d", label, "-sourcepath", java, join(android, "host/ControllerTrial.java")]);
  const swift = implementation ? [
    "bench/iphone/GateTLS.swift", "bench/iphone/PhoneIdentity.swift",
    "ios-app/V2/AccessProtocol.swift", "ios-app/D5EvoBleGateTests/HostProbe.swift",
  ].map(file => join(implementation, file)) : [
    "Newhaven/Core/Identity/GateSecurityError.swift", "Newhaven/Core/Identity/CertificateKey.swift",
    "Newhaven/Core/Identity/GateTrust.swift", "Newhaven/Core/Identity/JoinRequestCodec.swift",
    "Newhaven/Core/Bluetooth/GateTLS.swift", "Newhaven/Core/Domain/Access.swift",
    "Newhaven/Core/Domain/JoinRequest.swift", "Newhaven/Core/Domain/AccessError.swift",
    "Newhaven/Core/Protocol/AccessProtocol.swift", "NewhavenTests/Host/HostProbe.swift",
  ].map(file => join(repo, "ios", file));
  run(dir, "swiftc", [...swift, "-o", label + "-apple"]);
  return {
    Android: (step: string) => run(dir, "java", ["-cp", label, entry, step]),
    iPhone: (step: string) => run(dir, "./" + label + "-apple", [step]),
  };
}

function exercise(dir: string, clients: ReturnType<typeof compilePhones>) {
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
}

const dir = mkdtempSync(join(tmpdir(), "newhaven-host-"));
try {
  prepare(dir);
  controllerTests(dir);
  compileController(dir, "current-controller", ".gate-local/v2");
  compileController(dir, "current-renewed", "renewed");
  const current = compilePhones(dir, "current");
  copyFileSync(join(dir, "current-controller"), join(dir, "controller"));
  current.iPhone("share");
  current.Android("grant");
  run(dir, "./controller", ["--session-reset"]);
  assert.equal(readFileSync(join(dir, "pulses"), "utf8"), "PED\n");
  console.log("Peer changes after a lost reply preserved one simulated PED");
  rmSync(join(dir, "state"), {recursive: true});
  rmSync(join(dir, "pulses"));
  const profiles = [{name: "current", clients: current}];
  if (reference) {
    assert.deepEqual(readFileSync(join(reference, "test/fixtures/access-v2/wire.json")),
      readFileSync(join(repo, "protocol/fixtures/wire.json")));
    compileController(dir, "original-controller", ".gate-local/v2", reference);
    compileController(dir, "original-renewed", "renewed", reference);
    profiles.unshift({name: "original", clients: compilePhones(dir, "original", reference)});
  }
  for (const controller of profiles) {
    copyFileSync(join(dir, controller.name + "-controller"), join(dir, "controller"));
    copyFileSync(join(dir, controller.name + "-renewed"), join(dir, "renewed-controller"));
    for (const phone of profiles) {
      console.log("Controller", controller.name, "phones", phone.name);
      exercise(dir, phone.clients);
      continuity(dir, phone.clients.Android, phone.clients.iPhone);
    }
  }
} finally {
  rmSync(dir, { recursive: true, force: true });
}
