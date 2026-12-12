# Newhaven 2.1 iOS

Use Swift and the shared NewhavenV2 scheme in Newhaven.xcodeproj.
Keep the module, product, bundle ID, signing assumptions and iOS 17 minimum.
Keep NewhavenTests/Host/HostProbe.swift out of all iOS targets. The host
suite compiles the protocol, certificate issuer and TLS adapter separately.

## Boundaries

- Core/Domain owns access decisions, validated request values, paging and
  pending action reconciliation. Keep it independently type-checkable.
  Core/Protocol owns v3 framing, including operation 7. Keep the
  version check before rejecting a short, old reply. The upper 32 movement
  token bits identify the grant and the lower 32 identify the next movement.
- App/AccessModel.swift owns foreground authority. History only guides
  navigation. An unchecked phone and a denied phone have different hints.
  The permission callback and scene activation may arrive in either order.
  Resume only the requested status check. That check can complete staged
  Owner setup. Never retry a movement or mutation automatically.
- Core/Identity validates request text, certificate shape and public key
  fingerprints independently of loading the trust bundle and issuing a leaf.
  Preserve validation order, canonical encoding and error messages.
- Keep the gate-scoped identity pointer and the per-phone journal in
  Keychain. Core/Persistence owns the journal and role preferences.
  Select a replacement only after reopening the identity. Preserve the
  existing missing-key behavior. Never change persisted enum case names.
- Issue the self-signed P-256 phone leaf with the existing one-hour backdate
  and 365-day expiry. Keep the exact approved phone certificate. A gate
  certificate renewal uses the pinned key and must pass offline trust.
- Record intent before writing to TLS. A journal read failure blocks commands.
  Old grant and revoke cases lack a revision and require manual review.
  Publish switch values only after a complete roster with consistent flags
  and revision. A stale row can explain uncertainty but cannot be edited.
- Core/Bluetooth keeps one pinned TLS session per action on the main queue.
  Use a private Unix socket for Network.framework. Limit packets by both
  Bluetooth write sizes and 244 bytes, rejecting limits below 20. Serialize
  writes with responses and keep the 95-second timeout.
- Keep routes and display messages in App, screens and picker lifetimes
  in Features, and QR and file I/O in Core/Requests. Keep the picker
  mounted during camera consent and ignore selections after leaving Add
  device. A draft never restores authority. Keep the switch bound to the
  confirmed value even while UIKit animates it.

## Verification

Follow [README.md](README.md) with disposable public inputs and an isolated
simulator. The hosted tests use its Keychain and preferences. Keep Xcode
groups aligned with the folders. Share app sources and resources with the
simulator-only NavigationHost except for NewhavenApp.swift. Keep the test
entry point and fake exchange in NewhavenUITests/Support out of NewhavenV2.
Keep fixtures in ../protocol/fixtures and preserve the public trust build
phase in Scripts. Coordinate changes to host inputs with ../tests/.
Report simulator and physical-device evidence separately.
