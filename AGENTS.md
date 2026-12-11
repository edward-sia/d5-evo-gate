# AGENTS.md

## Project Role

This repository controls a real gate through a BLE-to-relay bridge. Treat every
change as safety-sensitive even when it looks like a small UI or docs edit. The
firmware is the source of truth for physical behavior; mobile apps are clients
that authenticate and write commands.

Android rules live in `android-app/AGENTS.md`. iOS rules live in
`ios-app/AGENTS.md`. `README.md` has the repository map.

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
- Never commit real passphrases or generated local secret files.
- When changing behavior, update README, AGENTS, and docs as part of the same work.

## Values Shared Across Firmware And Apps

The BLE UUIDs, the auth label `D5-EVO-AUTH-V1|` and the `2048` hash rounds
must match in all three places. Change them together:

- firmware: `include/app_config.h` (UUIDs) and `src/main.cpp` (auth)
- Android: `android-app/app/src/main/java/com/newhaven/gate/MainActivity.kt`
- iOS: `ios-app/D5EvoBleGate/GateBLEManager.swift`

## Code Style And Language Preference

- When writing new code in this repo, prefer TypeScript or Java if those are viable for the task. Existing subsystem languages still win for local edits: C++ for firmware, Kotlin for Android, Swift for iOS.
- Keep docs ASCII-only unless the existing file already needs non-ASCII.
- Follow the compact, direct style already used in the repo. Avoid generic IoT prose.

## Firmware Notes

`include/app_config_local.h` is included only when it exists. It overrides the
shared defaults in `include/app_config.h`.

`lib/gate_access/` is the start of Newhaven 2.1 per-phone access. It is not
used by `src/main.cpp` yet. Keep these rules when changing it:

- Each folder is one layer. Includes point down only: `infrastructure` may include `application` and `domain`, `application` may include `domain`, and `domain` includes neither.
- Put each test in `test/<layer>/test_*/` and include the header of the code under test directly. PlatformIO only links the library when a test file names one of its headers.
- Keep comments out of the code unless a line would mislead without one. Names and tests carry the meaning.
- Only the Owner changes the roster. Replacing the Owner needs a USB erase.
- Repeating a request that already holds returns `Ok` and writes nothing.
- A damaged or unreadable roster gives every phone no role. It never turns into a blank, provisionable gate on its own.
- The library must build on the host with `-std=c++11 -Wall -Wextra -Werror` and on the ESP32 Arduino toolchain.
- Do not name a C++ namespace `access`. It clashes with POSIX `access()` on the ESP32 toolchain.

Relevant checks:

```bash
pio run -e esp32-usb-c-38pin
pio test -e native
pio run -e esp32-usb-c-38pin -t upload --upload-port /dev/cu.usbserial-XXXX
pio device monitor -p /dev/cu.usbserial-XXXX -b 115200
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
- Android and iOS changes: see the check in each subproject AGENTS.md.

Always state clearly when hardware verification was not performed.

## Local Secrets

These files are ignored. Do not print or commit real values from them:

- `include/app_config_local.h`
- `android-app/gate.local.properties`
- `android-app/local.properties`
- `ios-app/D5EvoBleGate/Config/LocalSecrets.xcconfig`
