# AGENTS.md

## Project Role

This repository controls a real gate through a BLE-to-relay bridge. Treat every
change as safety-sensitive even when it looks like a small UI or docs edit. The
firmware is the source of truth for physical behavior; mobile apps are clients
that authenticate and write commands.

## Fast Map

- Root firmware: `src/main.cpp`, `include/app_config.h`, `include/app_config_local.example.h`, `platformio.ini`
- 2.1 access library: `lib/gate_access/src/` (`domain/`, `application/`, `infrastructure/`)
- Host unit tests: `test/<layer>/test_*/`, shared helpers in `test/support/`, fake ESP-IDF NVS headers in `test/fake_idf/`
- Android app: `android-app/app/src/main/java/com/newhaven/gate/MainActivity.kt`
- Android resources: `android-app/app/src/main/res/`
- iPhone app: `ios-app/D5EvoBleGate/GateBLEManager.swift`, `ios-app/D5EvoBleGate/ContentView.swift`
- iOS app assets: `ios-app/D5EvoBleGate/Assets.xcassets/`
- iOS config: `ios-app/D5EvoBleGate/Config/`
- Human architecture docs: `docs/architecture.md`

## Hard Invariants

- The supported command is pedestrian access through D5-Evo `PED` and `COM`.
- One supported hardware path: 38-pin ESP32 USB-C board, LM2596 buck regulator, 5V optocoupled relay.
- Relay control stays on `GPIO23`.
- Mobile apps write `PED`. Firmware also still accepts the legacy `TRIGGER` command.
- A stale BLE client must not be able to hold the controller indefinitely.
- Do not add gate-position sensing, `FRX`, `Status` input, or alternate board support unless explicitly requested.
- Keep relay control momentary.
- Keep the default relay polarity active-high unless bench evidence shows the relay is energized at idle.
- Keep firmware relay timing and cooldown authoritative.
- Keep the firmware, Android, and iOS BLE UUIDs in sync.
- Keep the auth label `D5-EVO-AUTH-V1|` and `2048` hash rounds in sync across firmware, Android, and iOS.
- Never commit real passphrases or generated local secret files.
- When changing behavior, update README, AGENTS, and docs as part of the same work.

## Code Style And Language Preference

- When writing new code in this repo, prefer TypeScript or Java if those are viable for the task. Existing subsystem languages still win for local edits: C++ for firmware, Kotlin for Android, Swift for iOS.
- Keep docs ASCII-only unless the existing file already needs non-ASCII.
- Follow the compact, direct style already used in the repo. Avoid generic IoT prose.

## Firmware Notes

`src/main.cpp` owns:

- BLE service/characteristic creation
- challenge generation with `esp_fill_random`
- SHA-256 auth response validation
- idle BLE client timeout and disconnect recovery
- relay pulse start/end
- cooldown and auth lockout state
- serial startup summary

`lib/gate_access/` is the start of Newhaven 2.1 per-phone access. It is not
used by `src/main.cpp` yet. Each folder is one layer:

- `domain/`: `Roster` (one Owner, up to 16 tenants, and the rules for changing them), `Device`, `DeviceId` and label rules. No I/O.
- `application/`: `AccessRegistry` keeps the in-memory roster equal to the saved copy. A failed save reloads the saved copy. `RosterRepository` is the storage port it calls.
- `infrastructure/`: `roster_codec` is the saved byte format, version 1. `NvsRosterRepository` saves it as one blob in the `gate_access` NVS partition.

Keep these rules when changing it:

- Includes point down only: `infrastructure` may include `application` and `domain`, `application` may include `domain`, and `domain` includes neither.
- Put each test in the folder of the layer it tests, and include the header of the code under test directly. PlatformIO only links the library when a test file names one of its headers.
- Keep comments out of the code unless a line would mislead without one. Names and tests carry the meaning.

- Only the Owner changes the roster. Replacing the Owner needs a USB erase.
- Repeating a request that already holds returns `Ok` and writes nothing.
- A damaged or unreadable roster gives every phone no role. It never turns into a blank, provisionable gate on its own.
- The libraries must build on the host with `-std=c++11 -Wall -Wextra -Werror` and on the ESP32 Arduino toolchain.
- Do not name a C++ namespace `access`. It clashes with POSIX `access()` on the ESP32 toolchain.

Local firmware config is included through `include/app_config_local.h` when
present. The shared defaults live in `include/app_config.h`.

Relevant checks:

```bash
pio run -e esp32-usb-c-38pin
pio test -e native
pio run -e esp32-usb-c-38pin -t upload --upload-port /dev/cu.usbserial-XXXX
pio device monitor -p /dev/cu.usbserial-XXXX -b 115200
```

## Android Notes

`MainActivity.kt` is intentionally self-contained. It owns:

- runtime Bluetooth permissions
- BLE scan filtered by service UUID
- `BluetoothGatt` connection and service discovery
- a serialized GATT operation queue
- local auth response calculation
- compact status presentation

Android 12+ uses `BLUETOOTH_SCAN` and `BLUETOOTH_CONNECT`; Android 11 and older
use `ACCESS_FINE_LOCATION` for BLE scanning. Guard direct BLE API calls so a
denied or revoked permission cannot crash the app.

Local Android auto-auth config is read from ignored `android-app/gate.local.properties`.
Launcher icons live in `android-app/app/src/main/res/mipmap-*` and are declared
from `AndroidManifest.xml`.

Relevant check:

```bash
cd android-app && ./gradlew testDebugUnitTest --tests com.newhaven.gate.BlePermissionPolicyTest
cd android-app && ./gradlew assembleDebug
```

## iOS Notes

`GateBLEManager.swift` owns BLE and auth state. `ContentView.swift` is the SwiftUI
presentation layer.

Local iOS auto-auth config is read from ignored
`ios-app/D5EvoBleGate/Config/LocalSecrets.xcconfig` through `Info.plist`.
App icons live in `ios-app/D5EvoBleGate/Assets.xcassets/AppIcon.appiconset`.

Relevant check:

```bash
xcodebuild -project ios-app/D5EvoBleGate.xcodeproj -scheme D5EvoBleGate -sdk iphonesimulator -configuration Debug build
```

## Documentation Requirements

When behavior changes, update all applicable docs:

- root `README.md` for human setup and operation
- root `AGENTS.md` for agent execution guidance
- `docs/architecture.md` for system, protocol, and state diagrams
- subproject README and AGENTS files when Android or iOS behavior changes

AGENTS.md is the only agent guide to maintain. Each `CLAUDE.md` is a one-line
`@AGENTS.md` import so Claude Code loads the same guide. Do not add content to it.

## Verification Expectations

- Docs-only changes: run text-level checks such as `rg` to verify names, UUIDs, and commands are consistent.
- Firmware changes: build with PlatformIO and, if hardware is available, bench-test the relay before live wiring.
- `lib/` changes: run `pio test -e native`.
- Android changes: build `assembleDebug`; test on a BLE-capable phone when touching permissions, scanning, GATT, or auth.
- Android permission changes: run the focused `BlePermissionPolicyTest` plus `assembleDebug` before phone testing.
- iOS changes: build with Xcode; test on a real iPhone for BLE behavior.

Always state clearly when hardware verification was not performed.

## Local Secrets

These files are ignored. Do not print or commit real values from them:

- `include/app_config_local.h`
- `android-app/gate.local.properties`
- `android-app/local.properties`
- `ios-app/D5EvoBleGate/Config/LocalSecrets.xcconfig`
