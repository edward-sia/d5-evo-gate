# AGENTS.md

## v1 reference

This folder contains the Android BLE client. It must remain a client for the
ESP32 firmware, not an authority for relay timing or safety behavior.

`BlePermissionPolicy.java` decides which runtime permissions each Android
version needs. Keep that decision there so `BlePermissionPolicyTest` covers it.

## Invariants

- Scan by the service UUID shared with firmware and iOS. See "Values Shared Across Firmware And Apps" in the root `AGENTS.md`.
- Write `PED` for the pedestrian trigger.
- Keep the auth algorithm identical to firmware and iOS.
- Keep GATT operations serialized through the queue.
- Disconnect when the activity stops so backgrounded phones release the gate.
- On Android 12+, require and guard `BLUETOOTH_SCAN` plus `BLUETOOTH_CONNECT`.
- On Android 11 and older, keep `ACCESS_FINE_LOCATION` for BLE scanning.
- Guard direct BLE API calls so a denied or revoked permission cannot crash the app.
- Local auto-auth config is read from ignored `gate.local.properties`. Do not commit it or `local.properties`.
- Keep launcher icons in `mipmap-*` and referenced from `AndroidManifest.xml`.

## Check

```bash
./gradlew testDebugUnitTest --tests com.newhaven.gate.BlePermissionPolicyTest
./gradlew assembleDebug
```

Run from `v1/android/`. Run the permission test before phone testing when
permissions change. For BLE behavior changes, also test on a real BLE-capable
Android phone.
