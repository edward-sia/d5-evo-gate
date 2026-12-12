# Newhaven 2.1 Android

Keep the single Java 17 app independent of other versions. Run the offline
checks in [README.md](README.md) with disposable public inputs only.
Do not install or access a device during an offline refactor.

Under `app/src/main/java/com/newhaven/gate/` keep these boundaries.

- `MainActivity` owns Android lifecycle and the worker. Preserve launcher
  registration order, generation checks and cancellation on stop. A granted
  permission resumes status only. Never replay a write.
- `GateSession`, `Page`, `AccessState` and `AccessPresentation` decide
  navigation and current access. Historical roles are display hints.
  Management requires live Owner access and a complete consistent roster.
  Keep compatibility flags and the conditional Legacy page.
- `AccessJournal` persists pending operations synchronously before sending.
  Keep preference names and commit/apply ordering. Only matching readback
  at the expected revision resolves an acknowledged management change.
- `KeySelection` and `DeviceIdentity` preserve gate-specific aliases,
  replacement ordering, protected key checks and the public phone.cer
  export on every load. No signing changes or production credentials.
- `AccessProtocol` retains version 3 and D5V2 QR compatibility. Keep the
  pure Java codec, TLS, session and host build free of Android dependencies.
  Update the shared contract only with explicit cross-platform approval.
- `AccessClient` serializes GATT and TLS callbacks. Keep the 15 s scan,
  95 s connection timeout, 10 s scanner reuse, 20-244 byte limits and
  sequence checks. TLS consumption can precede the first GATT write.
  Preserve uncertainty in that window and never claim physical movement.
- Keep day/night controls, launcher assets, request-only FileProvider,
  picker, QR limits, saved drafts and switch rollback intact. Test with
  synthetic state. Report compiled Android tests separately from runtime
  checks and identify any skipped hardware verification.
