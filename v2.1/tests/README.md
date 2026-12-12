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
node --test tests/*/*.test.mts
python3 -m unittest discover -s tests/tools -p test_owner.py
node tests/trust/run.mts
node tests/trust/build.mts
node tests/run.mts
```

- PlatformIO exercises access decisions, storage faults, mailbox handling,
  timing and cooldown on the host. See [firmware](../firmware/README.md)
  for platform flags and the six board profiles.
- [Firmware checks](firmware/) reject retired build flags and invalid board
  combinations. [Protocol](protocol/) covers shared frames and the Apple
  issuer. [Tools](tools/) checks offline certificate handling and simulates
  the local serial interface. [Storage](storage/) runs the NVS adapter and
  registry serialization checks. The NVS fake models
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
node --test tests/storage/registry.test.mts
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

The main matrix restarts the controller for each request. The separate
[session reset test](compatibility/session_reset.cpp) keeps one controller
process alive across successive authenticated peers. It drops a simulated
PED reply, reconnects as Owner and retries the stale tenant request to
verify that the reservation prevents a second pulse. The host uses fixed
time and an always-ready simulated output. Capacity tests combine sealed
synthetic schema 1 and schema 2 records to check rejection of all 63
incomplete combinations. They never convert installed data.

See [Android](../android/README.md) and [iOS](../ios/README.md) for
platform checks. No host test establishes physical BLE behavior, mobile
hardware key protection, flash reliability, contact timing or gate position.
