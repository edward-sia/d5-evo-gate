# AGENTS.md

## Scope

This folder contains the Android BLE client. It must remain a client for the
ESP32 firmware, not an authority for relay timing or safety behavior.

## Key File

- `app/src/main/java/com/newhaven/gate/MainActivity.kt`
- `app/src/main/java/com/newhaven/gate/BlePermissionPolicy.java`
- `app/src/test/java/com/newhaven/gate/BlePermissionPolicyTest.java`
- `app/src/main/AndroidManifest.xml`
- `app/src/main/res/layout/activity_main.xml`
- `app/src/main/res/values/strings.xml`
- `app/src/main/res/mipmap-*/ic_launcher*.png`
- `app/build.gradle.kts`

`MainActivity.kt` owns permissions, BLE scanning, `BluetoothGatt`,
characteristic reads and writes, the serialized operation queue, auth signing,
and UI state. `BlePermissionPolicy.java` keeps the Android 12+ vs legacy
runtime permission split testable.

## Invariants

- Scan by service UUID `4b8c2ec4-3f66-4f00-8a43-95f79d2c0cc1`.
- Write `PED` for the pedestrian trigger.
- Keep the auth algorithm identical to firmware and iOS.
- Keep GATT operations serialized through the queue.
- Disconnect when the activity stops so backgrounded phones release the gate.
- Keep local passphrase config in ignored `gate.local.properties`.
- On Android 12+, require and guard `BLUETOOTH_SCAN` plus `BLUETOOTH_CONNECT`.
- On Android 11 and older, keep `ACCESS_FINE_LOCATION` for BLE scanning.
- Do not commit `local.properties` or `gate.local.properties`.
- Keep launcher icons in `mipmap-*` and referenced from `AndroidManifest.xml`.

## Check

```bash
./gradlew testDebugUnitTest --tests com.newhaven.gate.BlePermissionPolicyTest
./gradlew assembleDebug
```

Run from `android-app/`. For BLE behavior changes, also test on a real BLE-capable
Android phone.

When auth logic changes, compare the algorithm with root `src/main.cpp` and
`ios-app/D5EvoBleGate/GateBLEManager.swift`.
