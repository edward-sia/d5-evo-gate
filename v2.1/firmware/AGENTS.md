# Newhaven 2.1 firmware

- Keep this PlatformIO project self-contained. Use C++11 with warnings as
  errors for native tests. Preserve the pinned ESP32 platform, GPIO23
  active-high output, 500 ms pulse, 5000 ms cooldown and partition bytes.
- Keep the Arduino entry point in `src/main.cpp`. ESP32 adapters live in
  `src/esp32/`. Hold the transport lock for shared peer and mailbox changes.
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
- Keep `lib/roster_reference/` excluded from all ESP32 profiles. Its
  original host tests exercise a separate prototype.
- Keep optional `include/app_config_local.h` private to this project. Preserve
  physical profile assertions and isolated cooldown overrides.
- Run the [platform-specific native tests and profile builds](README.md) with synthetic
  inputs and the relevant host checks in `../tests/`. Keep both generated
  slot checks. Report the limits of simulated evidence separately. No device
  access, upload, reset or installation as part of offline verification.
