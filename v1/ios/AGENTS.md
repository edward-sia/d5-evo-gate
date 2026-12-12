# AGENTS.md

## v1 reference

This folder contains the iPhone BLE client. It connects to the ESP32 controller
and writes commands; it does not own physical relay behavior.

## Invariants

- Scan by the service UUID shared with firmware and Android. See "Values Shared Across Firmware And Apps" in the root `AGENTS.md`.
- Write `PED` for the pedestrian trigger.
- Keep the auth algorithm identical to firmware and Android.
- Keep BLE and auth state in `GateBLEManager`. Keep `ContentView` focused on presentation.
- Keep CoreBluetooth operations serialized through the manager queue.
- Disconnect when the app scene leaves the foreground so backgrounded phones release the gate.
- Local auto-auth config comes from ignored `D5EvoBleGate/Config/LocalSecrets.xcconfig`. `Common.xcconfig` includes it if present, and `Info.plist` reads the values.
- Keep app icons in `Assets.xcassets` and selected by the Xcode project.

## Check

```bash
xcodebuild -project D5EvoBleGate.xcodeproj -scheme D5EvoBleGate -sdk iphonesimulator -configuration Debug build
```

Run from `v1/ios/`. For BLE behavior changes, also test on a real iPhone.
