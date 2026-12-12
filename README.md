# Newhaven Bluetooth gate

Newhaven gives approved phones nearby pedestrian access to a D5-Evo gate.
The ESP32 verifies each request and controls the momentary relay. The apps
report request results. The hardware has no gate-position sensor.

| Version | Firmware | Android | iPhone |
| --- | --- | --- | --- |
| **v2.1** per-phone certificates | [PlatformIO](v2.1/firmware/README.md) | [Java](v2.1/android/README.md) | [SwiftUI](v2.1/ios/README.md) |
| [v1 shared-phrase reference](v1/README.md) | [PlatformIO](v1/firmware/) | [Kotlin](v1/android/README.md) | [SwiftUI](v1/ios/README.md) |

Open the platform project inside the desired version. Each version builds
independently. Both generations retain the existing mobile app identifiers.
Installing a build can replace the existing app. No installation, controller
update or re-enrollment is needed to review the source.

## Finding v2.1 code

| Area | Start here |
| --- | --- |
| Android | [Features](v2.1/android/app/src/main/java/com/newhaven/gate/feature/) for phone, Owner and enrollment screens. [Core](v2.1/android/app/src/main/java/com/newhaven/gate/core/) for access state, protocol, presentation and platform adapters. |
| iOS | [App](v2.1/ios/Newhaven/App/) for composition and routes. [Features](v2.1/ios/Newhaven/Features/) for screens. [Core](v2.1/ios/Newhaven/Core/) for rules, identity, persistence and Bluetooth. |
| Firmware | [Controller](v2.1/firmware/src/) for the device and its transport. [Gate access](v2.1/firmware/lib/gate_access/src/) for membership, movement reservations and storage. |
| Verification | [Shared protocol fixtures](v2.1/protocol/fixtures/) and [offline suites](v2.1/tests/README.md). |

## Using v2.1

1. On a tenant phone, open **Request code** and show or share the request.
2. The Admin checks access near the gate, opens **Devices**, adds the phone
   by QR or saved image, verifies the request ID with the sender and confirms.
3. The tenant selects **Check access**, then **Pedestrian**. Each action uses
   a fresh authenticated connection. Wait for the result before continuing.

The Admin can disable, enable or remove an individual grant. If delivery is
uncertain, check the gate before making another request. A saved role is a
display hint. The controller decides current access.

See the [architecture](docs/architecture.md) and [v3 Bluetooth contract](v2.1/protocol/README.md)
for device identity, local Owner setup, compatibility and storage behavior.

## Offline development

The firmware, Android and iOS projects share public fixtures in
`v2.1/protocol/fixtures/`. The [test guide](v2.1/tests/README.md) covers the
original and refactored Java, Swift and C++ host combinations. From the
repository root on macOS, run the native tests without a connected board.
On Linux, use the [OpenSSL linker flags](v2.1/firmware/README.md).

```bash
pio test -d v2.1/firmware -e native
```

The previous Bluetooth checkout used `.gate-local/v2/` at the repository
root. The new projects use `v2.1/.gate-local/v2/`. The generator only
checks its current directory. Never generate a replacement for an installed
gate. Use the approved public fingerprint to verify existing build inputs.

For a **disposable development checkout only**, create matching synthetic
credentials in the ignored v2.1 folder. Requires Node.js with TypeScript
support and OpenSSL 3 on PATH. The generator refuses an existing identity.

```bash
cd v2.1
node tools/create-identity.mts
pio run -d firmware -e v2-isolated
(cd android && ./gradlew :app:testDebugUnitTest :app:assembleDebug)
(cd ios && xcodebuild -project Newhaven.xcodeproj -scheme NewhavenV2 -sdk iphonesimulator CODE_SIGNING_ALLOWED=NO build-for-testing)
```

The public phone inputs live in `v2.1/.gate-local/v2/public/`. Only the
controller build uses the private header. Keep signing inputs, private keys,
controller images, recovery files and local overrides out of Git. A synthetic
identity cannot replace the trust material for an installed gate.

## Hardware boundary

The supported assembly uses the 38-pin USB-C ESP32, LM2596 and 5V optocoupled
relay. Firmware owns active-high GPIO23, the 500 ms pulse and 5000 ms cooldown.
The contacts connect only to PED and COM. Keep existing safety wiring intact.
Host checks cannot establish contact timing, wiring, radio behavior or gate
movement.
