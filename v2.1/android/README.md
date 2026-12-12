# Newhaven 2.1 for Android

Standalone Java 17 project for Android 8.0 and newer. The app has package
`com.newhaven.gate`, version code 3 and version name 2.1. Its single module
is `:app`. Bluetooth is required. The camera is optional. Android 12 and
newer ask for Nearby devices, older Android versions ask for location.

## Source layout

The [Java app](app/src/main/java/com/newhaven/gate/) has a single
`MainActivity` that connects Android lifecycle events to the session.
`navigation` defines back destinations. `feature/phone` and `feature/owner`
render the screens. `feature/enrollment/presentation` owns the request
screen, scanner, document picker, certificate export and share actions.
`feature/enrollment/data` reads and writes images and public files.

Under `core/`, the domain builds access requests, holds replies and checks
roster consistency. The protocol package encodes requests and validates
replies. Both Android and the Java host use the same version 3 codec. Presentation
tracks the active screen, decides when to clear a reminder and formats role
history. Data adapters handle preferences, Android Keystore, Bluetooth and
TLS.

## Offline verification

The domain compiles on its own without the Android SDK or protocol code.

```sh
javac --release 17 -sourcepath '' -d "$(mktemp -d)" app/src/main/java/com/newhaven/gate/core/domain/*.java
```

Use SDK 34 and the checked-in Gradle wrapper. From this folder, with an
existing disposable public trust directory at `../.gate-local/v2/public/`,
run the following.

```sh
./gradlew :app:testDebugUnitTest :app:assembleDebug :app:assembleDebugAndroidTest
```

Pass `-PgateTrustDir=/absolute/path/to/public` for a separate public directory.
The previous project read `.gate-local/v2/public/` at the repository root.
The default is now `v2.1/.gate-local/v2/public/`. For an existing gate,
verify the approved public fingerprint before comparing builds. Never
regenerate an installed identity to populate this directory.
The build verifies `root.der`, `gate.der`, `server-name.txt` and `pin.hex`.
Only the certificates and server name become assets. The
`:app:prepareReleaseTrust` task also requires the name `gate.local` and
an independently verified `-PgatePinHex`. Keep keys and local SDK settings
out of source control.

Unit tests use the public [protocol fixtures](../protocol/fixtures/) and
simulated session, key and preference data. Assembly compiles the Android
tests without running them. The desktop [controller trial](app/host/ControllerTrial.java)
uses production Java wire and TLS code against a restarted simulated
controller. It does not run Android Keystore, radio callbacks or the UI.

The instrumentation suite launches the real Activity with a simulated
connection and isolated preferences. It checks refresh requests, Back,
disabled access and the export screen. The dialog cancellation checks use
Android 10 or newer. Identity tests use a disposable alias and export folder.
On a software-only Keystore the production loader must refuse the key.
The tests then exercise selection and public certificate export separately.
On a hardware-backed Keystore they reopen through the loader and check the
export both times. The physical key assertion is marked `@RequiresDevice`.

## Using the app

- **Check access** asks the gate for this phone's current role. A matching
  staged Admin selection completes through this same authenticated check.
  The public certificate export is under Settings > This phone > Advanced >
  Admin setup & recovery when available.
- **Request code** shows this phone's public QR. An Admin can scan it or
  import a saved request image in Devices > Add device. Check the sender
  and request ID before granting access.
- **Devices** requires a fresh Admin response. Changes are checked against
  the refreshed roster. Legacy access appears only when supported. While
  enabled, older apps can still use the shared phrase after a phone loses
  its individual access.
- **Pedestrian** requests a momentary action. The controller enforces timing.
  Acceptance does not establish the gate position. If delivery is uncertain,
  check the gate before acknowledging the reminder or requesting access again.
