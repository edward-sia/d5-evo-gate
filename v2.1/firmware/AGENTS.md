# Newhaven 2.1 firmware

- Keep this PlatformIO project self-contained. Use C++11 with warnings as
  errors for native tests. Preserve the pinned ESP32 platform, GPIO23
  active-high output, 500 ms pulse, 5000 ms cooldown and partition bytes.
- Keep the Arduino entry point in `src/main.cpp`. ESP32 adapters live in
  `src/esp32/`. Use `LockedPeer` in `src/esp32/ble/` for shared state.
  Release the lock before calling BLE, TLS or storage functions.
  Only the loop advances TLS, reads local selections and changes the registry.
  Reset the session before advertising again. Closing waits for the matching
  disconnect callback even after a 60-second session timeout.
- Keep exact DER matching, self-signature checks, generation checks, v3
  status-based Owner proof and the 120-second deadline. Never echo local
  secrets. Clear the USB buffer after every complete or discarded line.
- `access_v2::Registry` is the runtime authority. Preserve record bytes,
  verified write order and failure handling. Never substitute an older roster
  codec or retry uncertain PED output. Keep optional legacy paths behind
  `D5_LEGACY_COMPAT`.
- Keep TLS contexts and buffers private to `src/tls/tls_session.cpp`.
  Link the same implementation into the host controller and ESP32 builds.
- Keep optional `include/app_config_local.h` private to this project. Preserve
  the physical assertions and the two retired flag checks after local
  configuration. Pass the cooldown interval from the board to `src/output/`.
  Host timers must build without Arduino or local configuration.
- Run the [platform-specific native tests and profile builds](README.md) with synthetic
  inputs and the relevant host checks in `../tests/`. Keep both generated
  slot checks. Report the limits of simulated evidence separately. No device
  access, upload, reset or installation as part of offline verification.
