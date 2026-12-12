import XCTest
import CoreBluetooth

@testable import NewhavenV2

#if targetEnvironment(simulator)
final class PermissionTests: AccessTests {
    func testPermissionPromptContinuesOnlyOneStatusWhenActive() {
        let permission = TestBluetoothPermission()
        permission.authorization = .notDetermined
        let exchange = FakeExchange()
        let model = AccessModel(permission: permission) { exchange }
        model.prepare()
        model.checkAccess()
        model.checkAccess()
        XCTAssertEqual(permission.prompts, 1)
        XCTAssertTrue(model.busy)
        model.sceneChanged(.inactive)
        permission.authorization = .allowedAlways
        let callback = permission.changed
        callback?()
        XCTAssertTrue(exchange.requests.isEmpty)
        model.sceneChanged(.active)
        callback?()
        model.sceneChanged(.active)
        XCTAssertEqual(exchange.requests.map(\.action.code), [1])
        exchange.reply(.tenant)
        XCTAssertTrue(model.canRequestMovement)
        XCTAssertEqual(model.message, "Access confirmed")
    }

    func testPermissionCanResolveAfterReturningActive() {
        let permission = TestBluetoothPermission()
        permission.authorization = .notDetermined
        let exchange = FakeExchange()
        let model = AccessModel(permission: permission) { exchange }
        model.prepare()
        model.checkAccess()
        model.sceneChanged(.inactive)
        model.sceneChanged(.active)
        XCTAssertTrue(exchange.requests.isEmpty)
        permission.authorization = .allowedAlways
        permission.changed?()
        XCTAssertEqual(exchange.requests.map(\.action.code), [1])
    }

    func testCancelledOrBackgroundedPromptCannotStartAnExchange() {
        for background in [false, true] {
            let permission = TestBluetoothPermission()
            permission.authorization = .notDetermined
            let exchange = FakeExchange()
            let model = AccessModel(permission: permission) { exchange }
            model.prepare()
            model.checkAccess()
            let callback = permission.changed
            if background { model.sceneChanged(.background) } else { model.cancel() }
            permission.authorization = .allowedAlways
            model.sceneChanged(.active)
            callback?()
            XCTAssertFalse(model.busy)
            XCTAssertFalse(model.canRequestMovement)
            XCTAssertTrue(exchange.requests.isEmpty)
        }
    }

    func testDeniedPermissionDoesNotConnectAndSettingsChangeNeedsNewTap() {
        let permission = TestBluetoothPermission()
        permission.authorization = .notDetermined
        let exchange = FakeExchange()
        let model = AccessModel(permission: permission) { exchange }
        model.prepare()
        model.checkAccess()
        permission.authorization = .denied
        permission.changed?()
        XCTAssertEqual(model.message, "Allow Bluetooth in Settings")
        XCTAssertFalse(model.busy)
        permission.authorization = .allowedAlways
        model.sceneChanged(.active)
        XCTAssertTrue(exchange.requests.isEmpty)
        model.checkAccess()
        XCTAssertEqual(exchange.requests.map(\.action.code), [1])
    }

    func testFailedRecheckHidesPedestrianAndRequiresAnotherTap() {
        let exchange = FakeExchange()
        let model = AccessModel(permission: TestBluetoothPermission()) { exchange }
        model.prepare()
        model.checkAccess()
        exchange.reply(.tenant)
        XCTAssertTrue(model.canRequestMovement)
        model.checkAccess()
        exchange.completion?(.failure(AccessError("Access unconfirmed · Ask owner")))
        XCTAssertFalse(model.canRequestMovement)
        XCTAssertEqual(model.role, .none)
        model.sceneChanged(.inactive)
        model.sceneChanged(.active)
        XCTAssertEqual(exchange.requests.map(\.action.code), [1, 1])
    }

    func testDisconnectCopyDoesNotClaimRevocationOrSuggestRepeatingMovement() {
        let lost = "Bluetooth disconnected before acknowledgement"
        XCTAssertEqual(AccessClient.failureMessage(for: .status, detail: lost, authorization: .allowedAlways),
                       "Access unconfirmed · Ask owner")
        XCTAssertEqual(AccessClient.failureMessage(for: .pedestrian(0x100000001), detail: lost, authorization: .allowedAlways),
                       "Connection lost")
        XCTAssertEqual(AccessClient.failureMessage(for: .status, detail: "Wrong gate pin", authorization: .allowedAlways),
                       "Gate identity mismatch")
        XCTAssertEqual(AccessClient.failureMessage(for: .status, detail: lost, authorization: .denied),
                       "Allow Bluetooth in Settings")
    }
}
#endif
