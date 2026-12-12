# AGENTS.md

## Scope

Select the version and platform before editing. Read the closest AGENTS.md
and README. The [root README](README.md) maps the standalone projects.
Keep these guides and [architecture](docs/architecture.md) consistent.
AGENTS.md is the only agent guide format.

- `v1/` is the shared-phrase reference. Its firmware, Android and iOS
  projects build independently of v2.1.
- `v2.1/` is the Bluetooth certificate system. Follow the
  [firmware](v2.1/firmware/AGENTS.md), [Android](v2.1/android/AGENTS.md)
  and [iOS](v2.1/ios/AGENTS.md) guides. No cross-version imports.
- Preserve installed behavior during refactoring. Do not change app IDs,
  key aliases, trust decisions, enrollment, record formats, timers or UI
  behavior as part of a move. No Wi-Fi, additional actions or board profiles.

## Physical invariants

The only movement is momentary pedestrian access on D5-Evo PED and COM.
Use the 38-pin ESP32 USB-C board, LM2596, 5V optocoupled relay and GPIO23
active-high. Timing and cooldown belong to firmware. A stale client must
release the connection. No position sensing, FRX or Status input. Never
infer gate movement from an acknowledgement.

Keep computer-only checks separate from hardware work. Do not upload,
install, open a serial port, change credentials or operate a gate without
explicit authorization. State which physical checks remain unperformed.

## Values Shared Across Firmware And Apps

For v1 keep the UUIDs, `D5-EVO-AUTH-V1|` and 2048 rounds aligned in
`v1/firmware/include/app_config.h`, `v1/firmware/src/main.cpp`,
`v1/android/app/src/main/java/com/newhaven/gate/MainActivity.kt` and
`v1/ios/D5EvoBleGate/GateBLEManager.swift`. The apps write PED and the
firmware also accepts TRIGGER.

For v2.1 use the [wire contract](v2.1/protocol/README.md) and its fixtures.
Do not normalize role values, remove conditional fields or substitute another
roster implementation. Only the Owner administers tenants. Preserve the
local status-based setup and recovery path. Never treat damaged storage as
blank or retry an uncertain movement.

## Development checks

- Prefer Java or TypeScript where appropriate. Keep C++ for firmware,
  Kotlin in v1 Android and Swift for iOS. Preserve required build syntax.
- Keep access rules in domain, orchestration in application and storage
  and codecs in infrastructure. Dependencies point inward. Never use the
  namespace `access` on ESP32. Use C++11 with strict warnings for native code.
- In v2.1 keep the Java and Swift domains independently compilable. Put
  platform APIs and protocol conversion outside them. Organize screens by
  feature and mirror those boundaries in tests. Keep Xcode groups aligned
  with the filesystem. Update host compile inputs whenever sources move.
- Keep simulated permissions, credentials and roles in tests. Exercise
  the real Activity or SwiftUI screens with injected dependencies. Never
  ship test roles, transport switches or a software key fallback.
- Put native tests under `v2.1/firmware/test/<layer>/test_*/`. Include the
  production header and Unity directly so PlatformIO discovers the libraries.
- For source changes run the relevant commands in the [test guide](v2.1/tests/README.md)
  and the platform guides. Use the [reference checks](v1/README.md#development-checks)
  for v1. For docs check links, names, paths and commands.
- Never print or commit local secrets. Protect `.gate-local/`, local firmware
  headers, Gradle local properties, Xcode local overrides, signing files and
  recovery material. Only public fixtures belong in source control.
