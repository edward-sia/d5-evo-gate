# Newhaven 2.1 Android

Keep the single Java 17 app independent of other versions. Run the offline
checks in [README.md](README.md) with disposable public inputs only.
Do not install or access a device during an offline refactor.

Under `app/src/main/java/com/newhaven/gate/` keep these boundaries.

- `MainActivity` owns Android lifecycle and the worker. Preserve launcher
  registration order, generation checks and cancellation on stop. A granted
  permission resumes status only. Never replay a write.
- Keep `core/domain` independently compilable with Java 17. `Access` builds
  validated requests and holds reply values, including the operation and role IDs
  used in preferences. `AccessState` decides current access and roster consistency.
  `navigation/Page` defines parent routes. Keep `core/presentation/GateSession`
  and `AccessPresentation` free of Android dependencies. Historical roles are display hints.
  Management requires live Owner access and a complete consistent roster.
  Keep compatibility flags and the conditional Legacy page.
- `core/data/AccessJournal` persists pending operations synchronously before
  sending. Keep preference names and commit/apply ordering. The session
  resolves an acknowledged management change only after matching readback
  at the expected revision. The presenter owns stored labels and display text.
- `core/data/identity` preserves gate-specific aliases,
  replacement ordering, protected key checks and the public phone.cer
  export on every load. No signing changes or production credentials.
- `core/protocol` owns version 3 encoding, reply validation, flag decoding
  and D5V2 QR compatibility. The codec imports domain values. Keep the
  pure Java codec, TLS, session and host build free of Android dependencies.
  Update the shared contract only with explicit cross-platform approval.
- `core/data/bluetooth/AccessClient` serializes GATT and TLS callbacks.
  Keep TLS and pinning in `core/data/transport`. Keep the 15 s scan,
  95 s connection timeout, 10 s scanner reuse, 20-244 byte limits and
  sequence checks. TLS consumption can precede the first GATT write.
  Preserve uncertainty in that window and never claim physical movement.
- Keep phone and Owner screens under `feature/`. The enrollment feature
  owns the request screen, scan, picker, export and sharing callbacks.
  Register permissions first, then the picker, certificate destination
  and scanner. Preserve day/night controls, launcher assets, request-only
  FileProvider, QR limits, saved drafts and switch rollback. Test with
  synthetic state. Report compiled Android tests separately from runtime
  checks and identify any skipped hardware verification. Mirror packages
  in tests. Inject a disposable `GateAccess` before launching Activity tests.
