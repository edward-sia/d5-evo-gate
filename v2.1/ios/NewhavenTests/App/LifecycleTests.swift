import XCTest

@testable import NewhavenV2

#if targetEnvironment(simulator)
final class LifecycleTests: AccessTests {
    func testNewLaunchAndBackgroundDoNotGrantAccess() {
        let model = AccessModel()
        model.prepare()
        XCTAssertFalse(model.canRequestMovement)
        XCTAssertFalse(model.isOwner)
        XCTAssertFalse(model.canManage)
        model.leaveForeground()
        XCTAssertTrue(model.roster.isEmpty)
        XCTAssertNil(model.revision)
    }

    func testInterruptedPedestrianRequestNeedsAcknowledgementAndFreshTap() throws {
        let exchange = FakeExchange()
        let model = AccessModel(permission: TestBluetoothPermission()) { exchange }
        model.prepare()
        let phone = try XCTUnwrap(model.phone)
        let journal = PendingStore(scope: "v2.\(phone.request.gate.hex).\(phone.request.id.hex)")
        defer { try? journal.clear() }
        model.checkAccess()
        exchange.reply(.tenant)
        XCTAssertTrue(model.canRequestMovement)
        XCTAssertFalse(model.isOwner)
        model.pedestrian()
        model.sceneChanged(.inactive)
        model.sceneChanged(.active)
        XCTAssertFalse(model.busy)
        XCTAssertFalse(model.canRequestMovement)
        XCTAssertEqual(model.pending, .movement)
        let reopened = AccessModel(permission: TestBluetoothPermission()) { exchange }
        reopened.prepare()
        XCTAssertEqual(reopened.pending, .movement)
        XCTAssertFalse(reopened.canReplaceKey)
        reopened.checkAccess()
        exchange.reply(.tenant)
        reopened.pedestrian()
        XCTAssertEqual(exchange.requests.map(\.action.code), [1, 5, 1])
        reopened.clearMovementWarning()
        reopened.pedestrian()
        XCTAssertEqual(exchange.requests.map(\.action.code), [1, 5, 1, 5])
        exchange.reply(.none, result: .denied)
        XCTAssertFalse(reopened.canRequestMovement)
        XCTAssertFalse(reopened.isOwner)
    }

    func testRoleHintsNeverRestoreAuthorityAndSetupStaysHiddenForTenants() throws {
        let exchange = FakeExchange()
        let model = AccessModel(permission: TestBluetoothPermission()) { exchange }
        model.prepare()
        let phone = try XCTUnwrap(model.phone)
        let scope = "v2.\(phone.request.gate.hex).\(phone.request.id.hex)"
        UserDefaults.standard.removeObject(forKey: scope + ".last")
        UserDefaults.standard.removeObject(forKey: scope + ".role")
        let fresh = AccessModel()
        fresh.prepare()
        XCTAssertNil(fresh.lastRole)
        XCTAssertTrue(fresh.showsSetup)
        XCTAssertTrue(fresh.offersRequest)
        UserDefaults.standard.set("Pedestrian access · Yesterday", forKey: scope + ".last")
        let upgraded = AccessModel()
        upgraded.prepare()
        XCTAssertFalse(upgraded.showsSetup)
        for role in [AccessRole.tenant, .disabled, .owner] {
            model.checkAccess()
            exchange.reply(role, available: role == .owner)
            XCTAssertEqual(model.legacyAvailable, role == .owner)
            XCTAssertEqual(model.canReplaceKey, role != .owner)
            model.sceneChanged(.background)
            model.sceneChanged(.active)
            let reopened = AccessModel()
            reopened.prepare()
            for current in [model, reopened] {
                XCTAssertEqual(current.lastRole, role)
                XCTAssertEqual(current.showsSetup, role == .owner)
                XCTAssertTrue(current.canReplaceKey)
                XCTAssertFalse(current.offersRequest)
                XCTAssertFalse(current.canManage)
                XCTAssertFalse(current.canRequestMovement)
                XCTAssertFalse(current.legacyAvailable)
            }
        }
        XCTAssertEqual(exchange.requests.map(\.action.code), [1, 1, 1])
        model.checkAccess()
        exchange.cancel()
        XCTAssertEqual(model.lastRole, .owner)
        XCTAssertTrue(model.canReplaceKey)
        XCTAssertEqual(model.phone?.request.id, phone.request.id)
        model.checkAccess()
        XCTAssertFalse(model.canReplaceKey)
        exchange.reply(.none, result: .denied)
        XCTAssertEqual(model.lastRole, AccessRole.none)
        XCTAssertTrue(model.offersRequest)
        model.checkAccess()
        exchange.reply(.tenant)
        XCTAssertFalse(model.offersRequest)
        XCTAssertTrue(model.canRequestMovement)
    }

    func testOnlyCurrentImportCanSetDraftEvenAfterCameraInterruption() throws {
        let exchange = FakeExchange()
        let model = AccessModel(permission: TestBluetoothPermission()) { exchange }
        model.prepare()
        let request = try JoinRequest(gate: XCTUnwrap(model.trust).id, certificate: certificate())
        model.checkAccess()
        exchange.reply(.owner)
        model.refreshDevices()
        exchange.reply(.owner)
        let old = try XCTUnwrap(model.beginImport())
        model.cancelImport()
        model.finishImport(old, .success(request))
        XCTAssertNil(model.draft)
        let current = try XCTUnwrap(model.beginImport())
        model.sceneChanged(.background)
        model.finishImport(current, .success(request))
        model.finishImport(old, .failure(AccessError("Stale")))
        XCTAssertEqual(model.draft, request)
        XCTAssertNotEqual(model.message, "Stale")
        model.sceneChanged(.active)
        XCTAssertFalse(model.canManage)
        XCTAssertEqual(exchange.requests.map(\.action.code), [1, 2])
        model.checkAccess(includeDevices: true)
        exchange.reply(.owner)
        exchange.reply(.owner)
        XCTAssertEqual(model.draft, request)
        XCTAssertTrue(model.canManage)
    }

    func testExplicitManagementRefreshChecksRoleAndReadsWithoutRepeatingOnResume() {
        let exchange = FakeExchange()
        let model = AccessModel(permission: TestBluetoothPermission()) { exchange }
        model.prepare()
        model.checkAccess(includeDevices: true)
        exchange.reply(.owner)
        exchange.reply(.owner)
        XCTAssertTrue(model.canManage)
        model.sceneChanged(.background)
        model.sceneChanged(.active)
        model.checkAccess()
        exchange.reply(.owner)
        XCTAssertFalse(model.canManage)
        XCTAssertEqual(exchange.requests.map(\.action.code), [1, 2, 1])
    }

    func testDisabledPhoneCannotMoveAndNewTokenIsRequiredAfterEachAcceptance() throws {
        let exchange = FakeExchange()
        var now = Date()
        let model = AccessModel(permission: TestBluetoothPermission(), now: { now }) { exchange }
        model.prepare()
        let phone = try XCTUnwrap(model.phone)
        let journal = PendingStore(scope: "v2.\(phone.request.gate.hex).\(phone.request.id.hex)")
        defer { try? journal.clear() }
        model.checkAccess()
        exchange.reply(.disabled)
        XCTAssertFalse(model.canRequestMovement)
        XCTAssertFalse(model.isOwner)
        XCTAssertEqual(model.message, "Access disabled")
        model.pedestrian()
        XCTAssertEqual(exchange.requests.count, 1)
        model.checkAccess()
        exchange.reply(.tenant, token: 0x300000001)
        model.pedestrian()
        XCTAssertTrue(model.sendingMovement)
        XCTAssertTrue(try exchange.requests.last!.frame().hex.hasSuffix("0000000300000001"))
        exchange.reply(.tenant, token: 0x300000002)
        XCTAssertEqual(model.cooldownSeconds, 5)
        XCTAssertFalse(model.sendingMovement)
        now.addTimeInterval(4.9)
        XCTAssertEqual(model.cooldownSeconds, 1)
        model.pedestrian()
        XCTAssertFalse(model.canRequestMovement)
        XCTAssertEqual(exchange.requests.count, 3)
        now.addTimeInterval(0.1)
        XCTAssertEqual(model.cooldownSeconds, 0)
        model.pedestrian()
        XCTAssertTrue(try exchange.requests.last!.frame().hex.hasSuffix("0000000300000002"))
        exchange.reply(.tenant, token: 0x300000003)
    }
}
#endif

#if targetEnvironment(simulator)
extension LifecycleTests {
    func testLateOwnerReplyCannotRestoreAuthorityAfterCancellation() {
        let first = FakeExchange()
        let next = FakeExchange()
        var current = first
        let model = AccessModel(permission: TestBluetoothPermission()) { current }
        model.prepare()
        model.checkAccess(includeDevices: true)
        model.sceneChanged(.background)
        current = next
        model.sceneChanged(.active)
        model.checkAccess()
        first.reply(.owner, available: true)
        XCTAssertTrue(model.busy)
        XCTAssertFalse(model.isOwner)
        XCTAssertFalse(model.legacyAvailable)
        XCTAssertFalse(model.canRequestMovement)
        next.reply(.disabled)
        XCTAssertEqual(model.role, .disabled)
        XCTAssertEqual(first.requests.map(\.action.code), [1])
        XCTAssertEqual(next.requests.map(\.action.code), [1])
    }

    func testStoppedTLSRejectsReuseAndIgnoresLateInput() throws {
        let trust = try GateTrust.load()
        let phone = try DeviceIdentity.open(gate: trust.id)
        let session = try GateTLS(identity: phone.signingIdentity, serverName: trust.name,
                                  root: trust.root, pinnedLeaf: trust.leaf)
        session.onAuthenticated = { XCTFail("Unexpected authentication") }
        session.onCiphertext = { _ in XCTFail("Unexpected write") }
        session.onPlaintext = { _ in XCTFail("Unexpected reply") }
        session.onError = { XCTFail($0) }
        try session.start()
        session.stop()
        session.disconnected()
        session.receive(Data([1, 2, 3]))
        session.send(Data([4]))
        XCTAssertThrowsError(try session.start()) {
            XCTAssertEqual($0.localizedDescription, "TLS session already used")
        }
    }
}
#endif
