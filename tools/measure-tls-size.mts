// Compile-only comparison. Use a private temporary tree so ignored credentials
// from a normal developer checkout do not enter either image.
import { execFileSync } from "node:child_process";
import { copyFileSync, mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";

const root = fileURLToPath(new URL("../", import.meta.url));
const project = mkdtempSync(join(tmpdir(), "gate-tls-size-"));
const target = "esp32-usb-c-38pin";
const pio = process.env.PIO_EXECUTABLE || "pio";

// Include the real SDK handshake, certificate/key parsing, entropy, trust
// configuration and application data entry points in the linked image.
const symbols = [
  "ssl_config_defaults", "ssl_conf_authmode", "ssl_conf_ca_chain", "ssl_conf_verify",
  "ssl_conf_own_cert", "ssl_conf_ciphersuites", "ssl_conf_rng", "ssl_setup",
  "ssl_set_bio", "ssl_handshake", "ssl_read", "ssl_write", "ssl_free",
  "x509_crt_parse_der", "pk_parse_key", "ctr_drbg_seed", "entropy_func",
].map(name => "mbedtls_" + name);

try {
  for (const file of ["src/main.cpp", "include/app_config.h"]) {
    const destination = join(project, file);
    mkdirSync(dirname(destination), { recursive: true });
    copyFileSync(join(root, file), destination);
  }
  const config = readFileSync(join(root, "platformio.ini"), "utf8");
  const flags = symbols.map(symbol => "    -Wl,-u," + symbol).join("\n");
  writeFileSync(join(project, "platformio.ini"), config +
    "\n[env:tls-size]\nextends = env:" + target + "\nbuild_flags =\n" + flags + "\n");
  for (const env of [target, "tls-size"]) {
    execFileSync(pio, ["run", "--project-dir", project, "-e", env], { stdio: "inherit" });
  }
} finally {
  rmSync(project, { recursive: true, force: true });
}
