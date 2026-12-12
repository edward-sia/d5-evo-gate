# Newhaven 2.1 iOS

Use Swift and the shared NewhavenV2 scheme in Newhaven.xcodeproj.
Keep the module, product, bundle ID, signing assumptions and iOS 17 minimum.
Keep NewhavenTests/HostProbe.swift out of both iOS targets. The host suite
compiles it separately with the production protocol, issuer and TLS adapter.

## Boundaries

- Domain owns access decisions, request validation, paging and pending action
  reconciliation. Protocol owns v3 framing, including operation 7. Keep the
  version check before rejecting a short, old reply. The upper 32 movement
  token bits identify the grant and the lower 32 identify the next movement.
- Application/AccessModel.swift owns foreground authority. History only guides
  navigation. An unchecked phone and a denied phone have different hints.
  The permission callback and scene activation may arrive in either order.
  Resume only the requested status check. That check can complete staged
  Owner setup. Never retry a movement or mutation automatically.
- Infrastructure owns Keychain, preferences, public trust, TLS, Bluetooth
  and image I/O. Keep the gate-scoped tag pointer and the per-phone journal.
  Select a replacement only after reopening the identity. Preserve the
  existing missing-key behavior. Never change persisted enum case names.
- Issue the self-signed P-256 phone leaf with the existing one-hour backdate
  and 365-day expiry. Keep the exact approved phone certificate. A gate
  certificate renewal uses the pinned key and must pass offline trust.
- Record intent before writing to TLS. A journal read failure blocks commands.
  Old grant and revoke cases lack a revision and require manual review.
  Publish switch values only after a complete roster with consistent flags
  and revision. A stale row can explain uncertainty but cannot be edited.
- Keep one pinned TLS session per action on the main queue. Use a private
  Unix socket for Network.framework. Limit packets by both Bluetooth write
  sizes and serialize writes with responses. Keep the 95-second timeout.
- Presentation owns routes and native picker lifetimes. Keep the picker
  mounted during camera consent and ignore selections after leaving Add
  device. A draft never restores authority. Keep the switch bound to the
  confirmed value even while UIKit animates it.

## Verification

Follow [README.md](README.md) with disposable public inputs and an isolated
simulator. The hosted tests use its Keychain and preferences. Keep fixtures
in ../protocol/fixtures and preserve the public trust build phase. If changing
host source paths, coordinate the matching ../tests/ compile inputs.
Report simulator and physical-device evidence separately.
