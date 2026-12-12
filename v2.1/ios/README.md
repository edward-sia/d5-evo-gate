# Newhaven 2.1 for iPhone

Open `Newhaven.xcodeproj` and select `NewhavenV2`. The app targets iOS 17
or later. Its bundle ID is `com.newhaven.gate`, version 2.1, build 3.

## Access

**Check access** connects to the nearby controller over Bluetooth and
verifies the gate and phone certificates. A previous role can guide the
menus after relaunch. Only a fresh check grants access. Leaving the
foreground releases the connection.

- For a new tenant, show or share **Request code**. The Admin can scan the
  code or import the request image under **Settings > Devices > Add device**.
  Confirm the sender and request ID before granting access.
- For staged Admin setup or recovery, use **Settings > This phone > Advanced
  > Admin setup & recovery** to export the public certificate. After the USB
  step, use **Check access** near the gate to complete setup. Replacing a
  phone key can require Admin recovery or a new tenant grant.
- **Pedestrian** requests momentary access. The five-second countdown starts
  on acceptance. If no reply arrives, check the gate before acknowledging
  the reminder and deciding whether to make a new request.
- An Admin can enable, disable or delete tenants. A refresh checks the saved
  state after changes. On capable controllers **Legacy access** controls
  the older shared phrase. When enabled, older apps can retain access after
  an individual phone is disabled or deleted.

## Local build

Run from this folder. The build reads only the four public resources in
`../.gate-local/v2/public/` named `root.der`, `gate.der`, `server-name.txt`
and `pin.hex`. Use synthetic trust for offline checks. Keep keys and local
inputs out of Git. The verification phase checks exact DER, expiry of both
certificates, local chain, hostname and gate public key pin. Release also
requires `gate.local` and an independently verified `D5_V2_GATE_PIN`.

```sh
xcodebuild -project Newhaven.xcodeproj -scheme NewhavenV2 \
  -sdk iphonesimulator -configuration Debug CODE_SIGNING_ALLOWED=NO build-for-testing
```

Run hosted tests only on a disposable simulator. Set `SIMULATOR_ID` to that
simulator's UDID. Leave Xcode's default simulator signing enabled for
Keychain access. Tests use synthetic identities, simulated permissions,
fake exchanges and the shared [wire fixture](../protocol/fixtures/wire.json).

```sh
xcodebuild -project Newhaven.xcodeproj -scheme NewhavenV2 \
  -sdk iphonesimulator -configuration Debug -parallel-testing-enabled NO \
  -destination "platform=iOS Simulator,id=$SIMULATOR_ID" test
```

The macOS [host probe](NewhavenTests/HostProbe.swift) exchanges TLS records
with a fresh simulated controller process for each request. It bypasses
CoreBluetooth. Neither suite verifies radio behavior, physical Secure
Enclave protection, camera hardware or relay movement.
