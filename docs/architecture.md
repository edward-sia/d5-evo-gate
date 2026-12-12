# Architecture

## Newhaven v2.1

Each platform is a standalone project. The only shared runtime contract is
[Bluetooth v3](../v2.1/protocol/README.md). The phone stores a private key
handle and a public certificate. The gate stores approved public certificates,
membership and a separate record of consumed movement tokens.

```mermaid
flowchart LR
  Phone[Android or iPhone] <-->|BLE frames| GATT[ESP32 GATT]
  GATT <--> TLS[Mutual TLS]
  TLS --> Handler[Authenticated request]
  USB[Local Owner selection] --> Handler
  Handler --> Registry[Registry]
  Registry <--> Store[Verified NVS records]
  Handler -->|PED after reservation| Pulse[Momentary output]
```

The Arduino loop serializes TLS, local setup and access decisions. The BLE
callbacks move frames through a bounded mailbox. One authenticated session
carries one operation. The phone's request code contains public information.
It does not itself grant access. Only the Owner can manage tenants.

### Owner setup and recovery

The local setup tool selects a public phone certificate for a specific gate.
The selected phone must authenticate and request status within 120 seconds.
The same status request completes a staged recovery after local verification.
Cancel, timeout or reset clears the pending selection. A lost reply does not
establish whether the selection committed. Preserve existing recovery files
and verify the current state before acting.

### Membership and persistence

The `access_v2::Registry` in `v2.1/firmware/lib/gate_access/src/` is the
running authority. Domain holds device validation and member lookup. The
application coordinates roster changes and PED reservations. Infrastructure
encodes records, verifies their SHA-256 digests and accesses the dedicated
NVS partition. A change in grant generation invalidates the previous token.

- [Membership](../v2.1/firmware/lib/gate_access/src/domain/membership.cpp)
  checks authorization and validates the operation before computing a receipt.
  A matching saved request returns its original result before the stale
  revision check. A no-op leaves the revision and flash untouched.
- [Movement](../v2.1/firmware/lib/gate_access/src/domain/movement.cpp)
  decides whether the next token may be consumed. The
  [registry](../v2.1/firmware/lib/gate_access/src/application/registry.cpp)
  writes the reservation before the controller can call the output driver.
- [Verified records](../v2.1/firmware/lib/gate_access/src/infrastructure/verified_records.cpp)
  owns readback and the commit sequence. Public command numbers and
  internal receipt operation numbers have separate meanings.

```mermaid
stateDiagram-v2
  [*] --> Unavailable
  Unavailable --> Blank: verified erased storage
  Unavailable --> Ready: both record families verified
  Blank --> Ready: selected phone proves possession and setup persists
  Ready --> Ready: verified operation
  Ready --> Unavailable: persistence fails
```

Each record family has a primary, mirror and digest. Both copies must match
the digest and decode for this gate. For example, an interrupted write
between copies can leave all phones without access. There is no automatic
fallback to an older roster or automatic erase. PED consumes a reservation
before asking the driver to pulse. A failure after reservation may still
report Busy. Neither a successful receipt nor a later status reveals position.

### Phone boundaries

Both apps use the same protocol examples and keep their platform-specific
decision order. Android's Activity connects the phone, Owner and enrollment
features to a session. The session decides when readback resolves a pending
write. Its preferences adapter stores the result. On iOS, the app model
coordinates features and delegates certificate checks, Bluetooth and the
Keychain journal to Core. The SwiftUI design system provides shared views.
Neither domain needs the UI toolkit to compile.

The UI tests use the real Android Activity and SwiftUI views. Android
supplies a fake gate before the Activity starts. iOS runs the screens in
a simulator-only navigation host. Neither changes the shipping identity.

See the [firmware profiles](../v2.1/firmware/README.md), [host verification](../v2.1/tests/README.md)
and [version map](../README.md).

## v1 reference

The rest of this guide describes the original phrase-based projects under
`v1/`. Their BLE service and authentication differ from certificate access.

### System Context

```mermaid
flowchart LR
    subgraph Phone["Phone"]
        Android["Android app\nKotlin + BluetoothGatt"]
        iOS["iPhone app\nSwiftUI + CoreBluetooth"]
    end

    subgraph Controller["ESP32 controller"]
        BLE["BLE GATT service"]
        Auth["Challenge-response auth"]
        RelayLogic["Pulse and cooldown logic"]
        GPIO["GPIO23 output"]
    end

    subgraph GateHardware["Gate hardware"]
        Relay["5V optocoupled relay"]
        DryContact["Dry contact\nCOM + NO"]
        Gate["D5-Evo\nPED + COM"]
    end

    Android -->|"scan, read, write"| BLE
    iOS -->|"scan, read, write"| BLE
    BLE --> Auth
    BLE --> RelayLogic
    Auth --> RelayLogic
    RelayLogic --> GPIO
    GPIO --> Relay
    Relay --> DryContact
    DryContact --> Gate
```

The ESP32 firmware is the only component that touches physical control. Mobile
apps do not know relay timing, cooldown timing, or pin polarity. They connect
over BLE, read status, sign an auth challenge when needed, and write commands.
The default relay polarity is active-high on `GPIO23`; at idle, relay `COM` to
`NO` must be open.
The firmware also owns BLE connection recovery: if a client stays connected
without GATT reads or writes for the idle timeout, the ESP32 clears auth state
and disconnects that client so advertising can resume for another phone.

### BLE Surface

| Surface | UUID | Owner | Direction |
| --- | --- | --- | --- |
| Service | `4b8c2ec4-3f66-4f00-8a43-95f79d2c0cc1` | Firmware | Advertised by ESP32, scanned by apps. |
| Command | `4b8c2ec4-3f66-4f00-8a43-95f79d2c0cc2` | Firmware | Apps write `AUTHRESP <hex>` or `PED`. |
| Controller status | `4b8c2ec4-3f66-4f00-8a43-95f79d2c0cc3` | Firmware | Apps read/subscribe. |
| Auth challenge | `4b8c2ec4-3f66-4f00-8a43-95f79d2c0cc4` | Firmware | Apps read before signing. |
| Info | `4b8c2ec4-3f66-4f00-8a43-95f79d2c0cc5` | Firmware | Apps read user-facing guidance. |
| Auth status | `4b8c2ec4-3f66-4f00-8a43-95f79d2c0cc6` | Firmware | Apps read/subscribe. |

The default `D5_EVO_BLE_CLIENT_IDLE_TIMEOUT_MS` is `60000 ms`. Reads and writes
refresh the firmware-side client activity timer; notifications do not. Mobile
apps also disconnect when they leave the foreground so the firmware timeout is a
backup for killed, locked, or unreachable clients.

### Trigger Sequence

```mermaid
sequenceDiagram
    participant App as Mobile app
    participant BLE as ESP32 BLE service
    participant Auth as ESP32 auth state
    participant Relay as Relay logic
    participant Gate as D5-Evo PED input

    App->>BLE: Scan for service UUID
    BLE-->>App: Advertises D5-EVO-Gate
    App->>BLE: Connect and discover characteristics
    App->>BLE: Read auth status, challenge, controller status, info
    alt Auth disabled
        App->>BLE: Write PED
    else Auth required
        App->>BLE: Read challenge
        App->>App: Compute 2048-round SHA-256 response
        App->>BLE: Write AUTHRESP <hex>
        BLE->>Auth: Validate response and rotate challenge
        Auth-->>App: Notify/read authorized
        App->>BLE: Write PED
    end
    BLE->>Relay: Request pedestrian pulse
    Relay->>Relay: Set GPIO23 active for 500 ms
    Relay->>Gate: Close dry contact across PED + COM
    Relay->>Relay: Start 5 second cooldown
```

### Firmware State Model

```mermaid
stateDiagram-v2
    [*] --> Booting
    Booting --> Ready: BLE started and relay idle
    Ready --> Pulsing: Valid PED command
    Pulsing --> Cooldown: Pulse duration elapsed
    Cooldown --> Ready: Cooldown elapsed
    Ready --> Locked: PED received without auth
    Locked --> Ready: Auth status sync or later refresh
    Ready --> BadCommand: Unknown command
    BadCommand --> Ready: Next cooldown/status update
    Pulsing --> Busy: PED received while relay active
    Busy --> Cooldown: Pulse duration elapsed
```

Controller statuses are strings published over BLE:

- `ready`
- `pulsing`
- `cooldown`
- `busy`
- `locked`
- `bad-command`

The firmware loop advances relay and cooldown state every `10 ms`.

### Auth State Model

```mermaid
stateDiagram-v2
    [*] --> Disabled: D5_EVO_AUTH_PIN empty
    [*] --> Required: D5_EVO_AUTH_PIN set
    Required --> Authorized: AUTHRESP matches current challenge
    Required --> Denied: AUTHRESP mismatch
    Authorized --> Required: Auth session expires
    Denied --> Required: Lockout expires
    Authorized --> Denied: Later AUTHRESP mismatch
```

Auth rules:

- Empty `D5_EVO_AUTH_PIN` disables auth.
- Non-empty `D5_EVO_AUTH_PIN` requires challenge-response before `PED`.
- A successful auth session lasts `30000 ms` by default.
- A failed auth attempt starts a `15000 ms` lockout by default.
- The challenge rotates after every auth attempt and on BLE connect/disconnect.
- Idle BLE client timeout clears any active auth session before disconnecting the client.

### Auth Response Algorithm

The firmware, Android app, and iOS app must match this exactly:

```text
label = "D5-EVO-AUTH-V1|"
challenge = uppercase(challenge_from_characteristic)
digest = SHA256(label + pin + challenge)
repeat 2047 times:
    digest = SHA256(digest + pin + challenge)
response = uppercase_hex(digest)
command = "AUTHRESP " + response
```

The challenge is 16 random bytes encoded as 32 uppercase hex characters. The PIN
or passphrase is never written to BLE.

### Mobile App Architecture

```mermaid
flowchart LR
    subgraph AndroidApp["Android"]
        AndroidUI["activity_main.xml + status presentation"]
        AndroidActivity["MainActivity.kt"]
        AndroidQueue["Serialized GATT operation queue"]
        AndroidHash["MessageDigest SHA-256 auth"]
    end

    subgraph IosApp["iOS"]
        SwiftUI["ContentView.swift"]
        BLEManager["GateBLEManager.swift"]
        IosQueue["Serialized CoreBluetooth operation queue"]
        CryptoKit["CryptoKit SHA-256 auth"]
    end

    AndroidUI --> AndroidActivity
    AndroidActivity --> AndroidQueue
    AndroidActivity --> AndroidHash
    AndroidQueue -->|"BLE GATT"| Firmware["ESP32 BLE firmware"]

    SwiftUI --> BLEManager
    BLEManager --> IosQueue
    BLEManager --> CryptoKit
    IosQueue -->|"BLE GATT"| Firmware
```

Both mobile apps follow the same control contract:

1. Request the platform BLE permissions.
2. Scan by service UUID.
3. Connect to the nearby controller.
4. Discover the command, status, auth challenge, info, and auth status characteristics.
5. Refresh status in a serialized BLE operation queue.
6. If auth is required, sign the challenge locally.
7. Write `PED`.
8. Disconnect when the app leaves the foreground.

Android 12 and newer require `BLUETOOTH_SCAN` and `BLUETOOTH_CONNECT` for this
flow. Android 11 and older require `ACCESS_FINE_LOCATION` for BLE scanning. The
Android app guards direct BLE API calls and clears local BLE state if permission
is denied or revoked while the app is active.

Launcher icons are packaging resources only. Android uses `mipmap` PNGs declared
from `AndroidManifest.xml`; iOS uses the `AppIcon` asset catalog selected by the
Xcode project.

## Safety Notes

- Build success does not prove safe wiring.
- BLE app success does not prove relay polarity is correct.
- Relay `COM` to `NO` must be open at idle and close only during the firmware pulse.
- The LM2596 must be adjusted to `5.0V` before powering ESP32 or relay.
- Relay output must remain momentary.
- Existing D5-Evo safety wiring must remain untouched.
