# Newhaven 2.1 Bluetooth firmware

Build from this directory with PlatformIO. Run `pio run -e v2-isolated` for
the default controller build. The native tests use CommonCrypto on macOS
and OpenSSL on Linux. On macOS run `pio test -e native`. On Linux install
the OpenSSL development headers and run
`PLATFORMIO_BUILD_FLAGS=-lcrypto pio test -e native`.

Use disposable credentials for verification. The original Bluetooth build
read `.gate-local/v2/` at the repository root. This project reads
`v2.1/.gate-local/v2/` instead. Active builds need `gate_identity.h` and the
two compatibility builds also need `legacy_config.h`. Verify the approved
public fingerprint when comparing builds. Never regenerate an installed
identity. Keep private inputs and all generated images out of Git.

The optional `include/app_config_local.h` belongs to this version alone.
It can supply the four relay and cooldown constants below. Keep profile
switches in `platformio.ini` so every source file sees them. Physical profiles
reject any change to `D5_EVO_RELAY_PIN` (23), `D5_EVO_RELAY_ACTIVE_LEVEL`
(HIGH), `D5_EVO_RELAY_PULSE_MS` (500) or `D5_EVO_COOLDOWN_MS` (5000).
Isolated builds honor the configured cooldown for simulated output. Defining
`D5_RADIO_BENCH` or `D5_BENCH_CONTACT` in compiler flags or the local header
stops the build.

| PlatformIO environment | PED | Phone access | Partition table |
| --- | --- | --- | --- |
| `v2-isolated` (default) | Simulated | Certificate | gate-access.csv |
| `v2-ped` | GPIO23 | Certificate | gate-access.csv |
| `v2-legacy-isolated` | Simulated | Certificate and optional legacy | gate-access.csv |
| `v2-legacy-ped` | GPIO23 | Certificate and optional legacy | gate-access.csv |
| `expanded-ped` | GPIO23 | Certificate | expanded.csv |
| `v2-inactive` | Held low | None | gate-access.csv |

`check_slot.py` checks the padded binary against both generated app slots.
A successful build establishes fit for that table only. It says nothing about
the layout or credentials on a particular gate. Do not use generic upload on
a provisioned controller.

## Control flow

The [Arduino entry point](src/main.cpp) connects the [ESP32 adapters](src/esp32/)
to the [access registry](lib/gate_access/src/). The host controller shares
the [TLS implementation](src/tls/), [protocol](src/protocol/) and
[Owner setup and PED decisions](src/application/) with the board.

1. The ESP32 accepts one peer. Acknowledged writes feed a bounded
   [mailbox](src/transport/mailbox.h).
   The Arduino loop handles TLS 1.2 and waits for each indication confirmation.
   Each connection carries one framed [v3 operation](../protocol/README.md).
2. The controller rebuilds trust from exact approved certificates, including
   the pending Owner if present. A complete idle USB line can select a phone
   with `SETUP` or `RECOVER`. That phone's authenticated status request
   commits the selection within 120 seconds. `CANCEL`, timeout or reset drops
   the pending selection. `INFO` reports gate ID and configuration state.
3. The registry checks membership and persists a PED reservation before
   output. The controller rechecks the grant and token. A failed output can
   consume a reservation. A missing reply cannot confirm gate movement.
4. The physical profiles use active-high GPIO23, a 500 ms pulse and a
   5000 ms cooldown after startup or a successful pulse. The
   [GPIO monitor](src/output/pulse_monitor.h)
   distinguishes timing uncertainty from a latched fault. It cannot measure
   contact closure or gate position.

Compatibility requires its own build, valid local configuration and the saved
Owner setting. Certificate-only builds leave it unavailable. The inactive
image includes neither the registry nor Bluetooth.
