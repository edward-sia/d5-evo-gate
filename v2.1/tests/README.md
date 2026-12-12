# Offline verification

Work from `v2.1/`. Use a disposable checkout on macOS with Node 22.22 or
later, OpenSSL 3, JDK 17 or later, a C++ compiler, Swift, Xcode, the Android
SDK and PlatformIO. The Apple host harness uses macOS 15 or newer to import
disposable identities into memory. Set `OPENSSL_PREFIX` if OpenSSL is
outside `/opt/homebrew/opt/openssl`. Use an OpenSSL build that supports
`-not_before` and `-not_after` in the fixture commands.

## Routine checks

```sh
pio test -d firmware -e native
node --test tests/*.test.mts
python3 -m unittest discover -s tests -p test_owner.py
node tests/native-trust/run.mts
node tests/build-trust.mts
node tests/run.mts
```

- PlatformIO exercises access decisions, storage faults, mailbox handling,
  timing and cooldown on the host. See [firmware](../firmware/README.md)
  for platform flags and the six board profiles.
- Node tests check the shared contract, Apple issuer, offline certificate
  tools, NVS adapter and record serialization. The NVS fake models
  selected failures and cannot establish physical flash behavior.
- Native trust compares platform decisions, including differing treatment
  of expired anchors. Build trust checks release inputs with disposable
  certificates. It uses offline Gradle and requires cached dependencies.
- The TLS matrix needs `MBED_DIR` pointing at a built Mbed TLS 2.28 tree
  or a compatible 4.1 installation. With 2.28, build the upstream library
  using `make lib` in its source directory and export that directory.
  The harness compiles Java, Swift and C++ and uses temporary files and
  pipes. Set `EXPECT_CLOCKLESS_HOST=1` only for a host library built
  without date validation. No test changes the system clock.

## Compare with the original Bluetooth release

To also run the original controller and host clients, set `BASELINE_DIR` to
a trusted clean export of the source revision. This compiles code from that
directory. Use the same export for the storage and interoperability tests.

```sh
export BASELINE_DIR="$(mktemp -d)"
git -C .. archive 36cd251abe5746a2ea18f9e305f965e9140c55b1 | tar -x -C "$BASELINE_DIR"
node --test tests/registry.test.mts
node tests/run.mts
```

The registry comparison checks all six records and the exact write trace
with short and maximum-sized records. Each reader loads the other writer's
output. The TLS test combines original and current controllers with original
and current phone clients. Each of those four combinations runs the four
Java and Swift Owner/tenant pairings. Each pairing must produce exactly
three simulated PED actions through grant, disable, enable, removal and
regrant. Each client/controller combination also checks gate renewal,
same-key phone certificate replacement and expiry. The standard run omits
the original checkout dependency.

See [Android](../android/README.md) and [iOS](../ios/README.md) for
platform checks. The controller process restarts for each request, uses a
fixed clock and has an always-ready simulated output. Separate unit tests
exercise connection reset, reservations and lost replies. The host harness
does not exercise physical BLE, the
mobile hardware keystores, NVS flash, relay contacts or an installed gate.
