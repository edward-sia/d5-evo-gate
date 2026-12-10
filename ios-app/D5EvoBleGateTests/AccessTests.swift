import XCTest
import UIKit
import CoreBluetooth
import CryptoKit
import Security
@testable import NewhavenV2

final class AccessTests: XCTestCase {
    let gate = Data(repeating: 0x42, count: 32)
    let requestID = UUID(uuidString: "00112233-4455-4677-8899-AABBCCDDEEFF")!

    func certificate() throws -> Data {
        let options: [CFString: Any] = [kSecAttrKeyType: kSecAttrKeyTypeECSECPrimeRandom,
                                        kSecAttrKeySizeInBits: 256]
        let key = try XCTUnwrap(SecKeyCreateRandomKey(options as CFDictionary, nil))
        return try PhoneCertificate.issue(key, commonName: "Test iPhone")
    }

    func testJoinRequestRoundTripAndGateBinding() throws {
        let request = try JoinRequest(gate: gate, certificate: certificate())
        XCTAssertTrue(request.text.hasPrefix("D5V2."))
        XCTAssertFalse(request.text.contains("="))
        XCTAssertEqual(request.shortID.count, 12)
        XCTAssertEqual(try JoinRequest(text: request.text, gate: gate), request)
        XCTAssertThrowsError(try JoinRequest(text: request.text, gate: Data(repeating: 0, count: 32)))
        XCTAssertThrowsError(try JoinRequest(text: request.text + "=", gate: gate))
        XCTAssertThrowsError(try JoinRequest(text: String(request.text.dropLast(4)), gate: gate))
        XCTAssertThrowsError(try JoinRequest(gate: gate, certificate: Data(repeating: 0, count: 769)))
    }

    func testPedestrianRequestBytesAndSplitReceipt() throws {
        let request = AccessRequest(.pedestrian(0x200000001), gate: gate, id: requestID)
        let expected = "003e030500112233445546778899aabbccddeeff00000000" + String(repeating: "42", count: 32) + "0000000200000001"
        XCTAssertEqual(try request.frame().hex, expected)
        var reply = try request.frame().prefix(20)
        reply[1] = 33
        reply.append(contentsOf: [0, 0, 0, 7, 0, 1, 1])
        reply.put(UInt64(0x200000002))
        var receiver = ReplyBuffer()
        for byte in reply.dropLast() {
            XCTAssertNil(try receiver.append(Data([byte]), for: request))
        }
        let receipt = try XCTUnwrap(receiver.append(Data(reply.suffix(1)), for: request))
        XCTAssertEqual(receipt.revision, 7)
        XCTAssertEqual(receipt.role, .tenant)
        XCTAssertTrue(receipt.grace)
        XCTAssertEqual(receipt.result, .ok)
    }

    func testRejectsWrongRequestIDsOversizeTrailingAndRoleMismatch() throws {
        let request = AccessRequest(.pedestrian(0x200000001), gate: gate, id: requestID)
        var bad = Data([0, 33, 3, 5]) + Data(repeating: 0, count: 16) + Data([0, 0, 0, 7, 0, 1, 0])
        bad.put(UInt64(0x200000002))
        var receiver = ReplyBuffer()
        XCTAssertThrowsError(try receiver.append(bad, for: request))
        bad.replaceSubrange(4..<20, with: try request.frame()[4..<20])
        bad[25] = 0
        for invalid in [Data([0,0]), Data([16,1]), bad + Data([0]), Data(bad.dropLast(2)) + Data([0,0])] {
            var fresh = ReplyBuffer()
            XCTAssertThrowsError(try fresh.append(invalid, for: request))
        }
    }

    func testFragmentedOldVersionRequestsAnUpdate() throws {
        var receiver = ReplyBuffer()
        let request = AccessRequest(.status, gate: gate)
        XCTAssertNil(try receiver.append(Data([0, 25]), for: request))
        XCTAssertThrowsError(try receiver.append(Data([2]), for: request)) { error in
            XCTAssertEqual(error.localizedDescription, "Update required")
        }
    }

    func testOwnerGrantFieldsAndUTF8Limits() throws {
        let request = try JoinRequest(gate: gate, certificate: certificate())
        let action = AccessAction.grant(request, " Alice ", " 5 ", 7)
        let frame = try AccessRequest(action, gate: gate, id: requestID).frame()
        XCTAssertEqual(Array(frame[20..<24]), [0, 0, 0, 7])
        XCTAssertTrue(frame.suffix(8).elementsEqual([5,65,108,105,99,101,1,53]))
        for label in [" ", "A\nB", String(repeating: "é", count: 25)] {
            XCTAssertThrowsError(try AccessRequest(.grant(request, label, "", 7), gate: gate).frame())
        }
        XCTAssertThrowsError(try AccessRequest(.grant(request, "Alice", String(repeating: "a", count: 25), 7), gate: gate).frame())
    }
}

private extension Data {
    init(hex: String) throws {
        guard hex.count.isMultiple(of: 2) else { throw AccessError.invalid }
        self.init()
        var remaining = hex[...]
        while !remaining.isEmpty {
            guard let byte = UInt8(remaining.prefix(2), radix: 16) else { throw AccessError.invalid }
            append(byte)
            remaining.removeFirst(2)
        }
    }
}

extension AccessTests {
    func testCrossPlatformVectors() throws {
        let url = try XCTUnwrap(Bundle(for: Self.self).url(forResource: "wire", withExtension: "json"))
        let json = try JSONDecoder().decode([String: String].self, from: Data(contentsOf: url))
        func bytes(_ key: String) throws -> Data { try Data(hex: XCTUnwrap(json[key])) }
        let gateID = try bytes("gateId")
        let join = try JoinRequest(text: XCTUnwrap(json["requestQR"]), gate: gateID)
        XCTAssertEqual(join.id, try bytes("phoneId"))
        XCTAssertEqual(join.certificate, try bytes("phoneDer"))
        XCTAssertEqual(join.shortID, "ABF178DBF354")
        let cases: [(String, AccessAction)] = [
            ("status", .status), ("list", .list(cursor: 0, revision: 0)),
            ("grant", .grant(join, try XCTUnwrap(json["label"]), try XCTUnwrap(json["unit"]), 7)),
            ("revoke", .delete(join.id, 8)), ("ped", .pedestrian(0x200000001)),
            ("disable", .setEnabled(join.id, false, 8)), ("enable", .setEnabled(join.id, true, 9)),
            ("legacyOn", .setLegacy(true, 7)), ("legacyOff", .setLegacy(false, 8))
        ]
        for (name, action) in cases {
            let request = AccessRequest(action, gate: gateID, id: requestID)
            XCTAssertEqual(request.nonce, try bytes("requestId"))
            XCTAssertEqual(try request.frame(), try bytes(name + "Request"), name)
            var buffer = ReplyBuffer()
            let receipt = try XCTUnwrap(buffer.append(bytes(name + "Response"), for: request))
            XCTAssertEqual(receipt.result, .ok)
            XCTAssertEqual(receipt.role, name == "ped" ? .tenant : .owner)
            if name == "legacyOn" || name == "legacyOff" {
                XCTAssertTrue(receipt.legacyAvailable)
                XCTAssertEqual(receipt.grace, name == "legacyOn")
            }
            if name == "list" {
                XCTAssertNil(receipt.next)
                XCTAssertEqual(receipt.devices, [Tenant(id: join.id, label: "Alice", unit: "2B", enabled: true, generation: 2)])
            }
        }
        let status = AccessRequest(.status, gate: gateID, id: requestID)
        let list = AccessRequest(.list(cursor: 0, revision: 0), gate: gateID, id: requestID)
        var statusBuffer = ReplyBuffer(), listBuffer = ReplyBuffer()
        let disabled = try XCTUnwrap(statusBuffer.append(bytes("disabledResponse"), for: status))
        XCTAssertEqual(disabled.role, .disabled)
        XCTAssertEqual(disabled.pedToken, 0)
        let rows = try XCTUnwrap(listBuffer.append(bytes("disabledListResponse"), for: list))
        XCTAssertEqual(rows.devices, [Tenant(id: join.id, label: "Alice", unit: "2B", enabled: false, generation: 9)])
        for (offset, value) in [(2, 2), (26, 4), (30, 0), (34, 0), (70, 2), (74, 0), (37, 5)] {
            var invalid = try bytes("listResponse")
            invalid[offset] = UInt8(value)
            var buffer = ReplyBuffer()
            XCTAssertThrowsError(try buffer.append(invalid, for: list))
        }
        for key in ["pedResponse", "disabledResponse"] {
            var forbidden = try bytes(key)
            forbidden[26] |= 2
            let action: AccessAction = key == "pedResponse" ? .pedestrian(0x200000001) : .status
            var receiver = ReplyBuffer()
            XCTAssertThrowsError(try receiver.append(forbidden, for: AccessRequest(action, gate: gateID, id: requestID)))
        }
        var impossible = try bytes("disabledResponse")
        impossible[30] = 1
        impossible[34] = 1
        var buffer = ReplyBuffer()
        XCTAssertThrowsError(try buffer.append(impossible, for: status))
        for token: UInt64 in [0, 1, 0x100000000] {
            XCTAssertThrowsError(try AccessRequest(.pedestrian(token), gate: gateID).frame())
        }
    }

    func testMutationRevisionMustMatchTheRequestedChangeWithoutWrapping() throws {
        let join = try JoinRequest(gate: gate, certificate: certificate())
        func decode(_ action: AccessAction, _ current: UInt32) throws -> Receipt? {
            let request = AccessRequest(action, gate: gate)
            var body = Data([3, action.code]) + request.nonce
            body.put(current)
            body.append(contentsOf: [0, 2, 0])
            body.put(UInt64(0x100000001))
            if case .grant = action { body.append(join.id) }
            var receiver = ReplyBuffer()
            return try receiver.append(Data([0, UInt8(body.count)]) + body, for: request)
        }
        for action in [AccessAction.grant(join, "Alice", "", 8), .delete(join.id, 8)] {
            XCTAssertNotNil(try decode(action, 9))
            XCTAssertThrowsError(try decode(action, 8))
            XCTAssertThrowsError(try decode(action, 10))
        }
        XCTAssertNotNil(try decode(.setLegacy(false, 8), 8))
        XCTAssertNotNil(try decode(.setLegacy(false, 8), 9))
        XCTAssertThrowsError(try decode(.setLegacy(false, 8), 10))
        XCTAssertThrowsError(try AccessRequest(.setLegacy(true, 0), gate: gate).frame())
        XCTAssertNotNil(try decode(.setEnabled(join.id, true, 8), 8))
        XCTAssertThrowsError(try decode(.setEnabled(join.id, true, 8), 10))
        XCTAssertNotNil(try decode(.setEnabled(join.id, true, .max), .max))
        XCTAssertThrowsError(try decode(.delete(join.id, .max), 0))
        XCTAssertThrowsError(try decode(.delete(join.id, .max), .max))
        for action in [AccessAction.grant(join, "Alice", "", 0), .delete(join.id, 0), .setEnabled(join.id, false, 0)] {
            XCTAssertThrowsError(try AccessRequest(action, gate: gate).frame())
        }
    }

    func testRequestImageRoundTripAfterJPEGSharing() throws {
        let join = try JoinRequest(gate: gate, certificate: certificate())
        let image = try RequestImage.render(join)
        let display = try RequestImage.render(join, caption: false)
        XCTAssertEqual(display.size.width, display.size.height)
        XCTAssertEqual(try RequestImage.decode(XCTUnwrap(display.pngData()), gate: gate), join)
        let compressed = try XCTUnwrap(image.jpegData(compressionQuality: 0.72))
        XCTAssertEqual(try RequestImage.decode(compressed, gate: gate), join)
        XCTAssertThrowsError(try RequestImage.decode(Data("invalid".utf8), gate: gate))
    }

    func testWrongPinAndMissingPinPreventUse() throws {
        let cert = try certificate()
        let pin = try GateTrust.id(for: cert).hex
        _ = try GateTrust(root: cert, leaf: cert, name: "gate.local", pin: pin)
        for invalid in ["", String(repeating: "0", count: 64)] {
            XCTAssertThrowsError(try GateTrust(root: cert, leaf: cert, name: "gate.local", pin: invalid))
        }
    }

    func testReadbackUsesFullKeyAndMovementNeedsUserDecision() throws {
        let first = Data(repeating: 0, count: 32)
        var second = first
        second[31] = 1
        XCTAssertEqual(first.shortID, second.shortID)
        let tenant = Tenant(id: first, label: "Alice", unit: "", enabled: true, generation: 8)
        let grant = PendingAction.change(first, .grant, 7)
        XCTAssertEqual(grant.readback([tenant], revision: 8), "Enabled")
        XCTAssertNil(grant.readback([tenant], revision: 9))
        XCTAssertNil(PendingAction.change(second, .grant, 7).readback([tenant], revision: 8))
        XCTAssertNil(PendingAction.change(first, .disable, 7).readback([tenant], revision: 8))
        XCTAssertNil(PendingAction.change(first, .enable, 8).readback([tenant], revision: 9))
        XCTAssertEqual(PendingAction.change(first, .delete, 8).readback([], revision: 9), "Device absent")
        XCTAssertNil(PendingAction.change(first, .delete, 8).readback([tenant], revision: 9))
        XCTAssertNil(PendingAction.movement.readback([tenant], revision: 8))
        XCTAssertNil(PendingAction.revoke(first).readback([], revision: 8))
        for value in [PendingAction.movement, .grant(first), .revoke(second), grant, .change(first, .disable, 9)] {
            XCTAssertEqual(try JSONDecoder().decode(PendingAction.self, from: JSONEncoder().encode(value)), value)
        }
    }

    func testPaginationRejectsDifferentRevisionsAndDuplicateIDs() throws {
        let tenant = Tenant(id: gate, label: "Alice", unit: "", enabled: true, generation: 1)
        var pages = DevicePages()
        try pages.append(Receipt(result: .ok, role: .owner, revision: 1, grace: false, devices: [tenant], next: 1, pedToken: 0x100000001, legacyAvailable: false))
        XCTAssertThrowsError(try pages.append(Receipt(result: .ok, role: .owner, revision: 2, grace: false, devices: [], next: nil, pedToken: 0x100000001, legacyAvailable: false)))
        XCTAssertThrowsError(try pages.append(Receipt(result: .ok, role: .owner, revision: 1, grace: false, devices: [tenant], next: nil, pedToken: 0x100000001, legacyAvailable: false)))
    }

    func testMixedLegacyFlagsInvalidateRosterAndUncertainSwitchNeedsExactReadback() throws {
        var pages = DevicePages()
        let tenant = Tenant(id: gate, label: "A", unit: "", enabled: true, generation: 1)
        try pages.append(Receipt(result: .ok, role: .owner, revision: 8, grace: true,
                                 devices: [tenant], next: 1, pedToken: 0x100000001, legacyAvailable: true))
        for (grace, available) in [(false, true), (true, false)] {
            XCTAssertThrowsError(try pages.append(Receipt(result: .ok, role: .owner, revision: 8, grace: grace,
                                                          devices: [], next: nil, pedToken: 0x100000001,
                                                          legacyAvailable: available)))
        }
        let pending = PendingAction.legacy(false, 8)
        XCTAssertNil(pending.readback([], revision: 9))
        XCTAssertNil(pending.readback([], revision: 9, legacy: true))
        XCTAssertNil(pending.readback([], revision: 10, legacy: false))
        XCTAssertEqual(pending.readback([], revision: 9, legacy: false), "Legacy access off")
        XCTAssertEqual(pending.readback([], revision: 8, legacy: false), "Legacy access off")
    }

    func testFourPagesFitAndSeventeenthDeviceFails() throws {
        var pages = DevicePages()
        func page(_ range: Range<Int>) -> Receipt {
            let rows = range.map { i in
                Tenant(id: Data(repeating: UInt8(i + 1), count: 32), label: "Same", unit: "",
                       enabled: i.isMultiple(of: 2), generation: UInt32(i + 1))
            }
            return Receipt(result: .ok, role: .owner, revision: 20, grace: false, devices: rows,
                           next: range.upperBound < 16 ? UInt16(range.upperBound) : nil, pedToken: 0x100000001, legacyAvailable: false)
        }
        for i in stride(from: 0, to: 16, by: 4) { try pages.append(page(i..<(i + 4))) }
        XCTAssertEqual(pages.devices.count, 16)
        XCTAssertThrowsError(try pages.append(page(16..<17)))
    }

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

    func testIdentityPersistsForThisGateAndSigns() throws {
        // A random gate scope keeps this test isolated from installed keys.
        let scope = Data(SHA256.hash(data: Data(UUID().uuidString.utf8)))
        let first = try DeviceIdentity.open(gate: scope)
        let again = try DeviceIdentity.open(gate: scope)
        XCTAssertEqual(first.request.id, again.request.id)
        var privateKey: SecKey?
        XCTAssertEqual(SecIdentityCopyPrivateKey(first.signingIdentity, &privateKey), errSecSuccess)
        let key = try XCTUnwrap(privateKey)
        let message = Data("Newhaven signing test".utf8)
        let signature = try XCTUnwrap(SecKeyCreateSignature(key, .ecdsaSignatureMessageX962SHA256, message as CFData, nil))
        let publicKey = try XCTUnwrap(SecKeyCopyPublicKey(key))
        XCTAssertTrue(SecKeyVerifySignature(publicKey, .ecdsaSignatureMessageX962SHA256, message as CFData, signature, nil))
        #if !targetEnvironment(simulator)
        XCTAssertNil(SecKeyCopyExternalRepresentation(key, nil))
        #endif
        let replacement = try DeviceIdentity.open(gate: scope, replace: true)
        XCTAssertNotEqual(replacement.request.id, first.request.id)
        XCTAssertEqual(try DeviceIdentity.open(gate: scope).request.id, replacement.request.id)
    }
}

extension AccessTests {
    func testInterruptedOperationPersistsAndBlocksOverwrite() throws {
        let key = UUID().uuidString
        let store = PendingStore(scope: key)
        defer { try? store.clear() }
        XCTAssertNil(try store.load())
        try store.begin(.movement)
        XCTAssertEqual(try PendingStore(scope: key).load(), .movement)
        XCTAssertThrowsError(try store.begin(.revoke(gate)))
        XCTAssertEqual(try store.load(), .movement)
        try store.clear()
        XCTAssertNil(try store.load())
    }
}

// These hosted state tests use the app’s journal. Run them only on a disposable simulator.
#if targetEnvironment(simulator)
private final class FakeExchange: AccessExchange {
    var requests = [AccessRequest]()
    var completion: ((Result<Receipt, Error>) -> Void)?

    func start(_ request: AccessRequest, trust: GateTrust, phone: DeviceIdentity,
               willSend: @escaping () throws -> Void,
               completion: @escaping (Result<Receipt, Error>) -> Void) {
        do {
            try willSend()
            requests.append(request)
            self.completion = completion
        } catch { completion(.failure(error)) }
    }

    func cancel() { completion?(.failure(AccessError("Disconnected"))) }

    func reply(_ role: AccessRole, result: AccessResult = .ok, revision: UInt32 = 7,
               devices: [Tenant] = [], token: UInt64 = 0x100000001, grace: Bool = true,
               available: Bool = false) {
        completion?(.success(Receipt(result: result, role: role, revision: revision, grace: grace,
                                     devices: devices, next: nil,
                                     pedToken: result == .ok && role.canMove ? token : 0,
                                     legacyAvailable: available)))
    }
}

extension AccessTests {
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

    func testDisableDuplicateImportAndAmbiguousReadbackAcrossRestart() throws {
        let exchange = FakeExchange()
        let model = AccessModel(permission: TestBluetoothPermission()) { exchange }
        model.prepare()
        let phone = try XCTUnwrap(model.phone)
        let journal = PendingStore(scope: "v2.\(phone.request.gate.hex).\(phone.request.id.hex)")
        defer { try? journal.clear() }
        let request = try JoinRequest(gate: phone.request.gate, certificate: certificate())
        let enabled = Tenant(id: request.id, label: "A", unit: "", enabled: true, generation: 5)
        let disabled = Tenant(id: request.id, label: "A", unit: "", enabled: false, generation: 8)
        model.checkAccess()
        exchange.reply(.owner)
        model.refreshDevices()
        exchange.reply(.owner, devices: [enabled])
        model.setEnabled(false, for: enabled)
        XCTAssertEqual(model.roster, [enabled])
        exchange.reply(.owner, revision: 8)
        XCTAssertEqual(model.roster, [enabled])
        XCTAssertFalse(model.canManage)
        model.delete(enabled)
        exchange.reply(.owner, revision: 8, devices: [disabled])
        XCTAssertEqual(model.roster, [disabled])
        XCTAssertNil(model.pending)
        model.draft = request
        model.grant(request, label: "B", unit: "")
        model.setEnabled(true, for: enabled)
        XCTAssertEqual(exchange.requests.map(\.action.code), [1, 2, 6, 2])
        model.setEnabled(true, for: disabled)
        exchange.cancel()
        let reopened = AccessModel(permission: TestBluetoothPermission()) { exchange }
        reopened.prepare()
        XCTAssertEqual(model.unconfirmedDevice, disabled)
        XCTAssertFalse(model.canManage)
        model.sceneChanged(.background)
        XCTAssertNil(model.unconfirmedDevice)
        XCTAssertEqual(reopened.pending, .change(request.id, .enable, 8))
        reopened.checkAccess()
        exchange.reply(.owner, revision: 10)
        exchange.reply(.owner, revision: 10, devices: [enabled])
        XCTAssertFalse(reopened.canManage)
        XCTAssertNotNil(reopened.pending)
        XCTAssertEqual(exchange.requests.map(\.action.code), [1, 2, 6, 2, 6, 1, 2])
        reopened.abandonManagementReminder()
        XCTAssertNil(reopened.pending)
    }

    func testLegacyControlRequiresCapableOwnerAndMatchingRosterRevision() throws {
        let exchange = FakeExchange()
        let model = AccessModel(permission: TestBluetoothPermission()) { exchange }
        model.prepare()
        let phone = try XCTUnwrap(model.phone)
        let journal = PendingStore(scope: "v2.\(phone.request.gate.hex).\(phone.request.id.hex)")
        defer { try? journal.clear() }
        model.checkAccess()
        exchange.reply(.tenant)
        model.setLegacy(false, expected: 7)
        XCTAssertFalse(model.legacyAvailable)
        model.checkAccess()
        exchange.reply(.owner)
        model.refreshDevices()
        exchange.reply(.owner, grace: false)
        model.setLegacy(true, expected: 7)
        XCTAssertFalse(model.legacyAvailable)
        XCTAssertEqual(exchange.requests.map(\.action.code), [1, 1, 2])
        model.refreshDevices()
        exchange.reply(.owner, grace: false, available: true)
        XCTAssertTrue(model.legacyAvailable)
        model.setLegacy(true, expected: 6)
        model.setLegacy(false, expected: 7)
        XCTAssertEqual(exchange.requests.count, 4)
        model.setLegacy(true, expected: 7)
        model.setLegacy(true, expected: 7)
        XCTAssertFalse(model.grace)
        XCTAssertEqual(model.pending, .legacy(true, 7))
        exchange.reply(.owner, revision: 8, grace: true, available: true)
        XCTAssertEqual(model.pending, .legacy(true, 7))
        XCTAssertFalse(model.grace)
        XCTAssertNil(model.revision)
        exchange.reply(.owner, revision: 8, grace: true, available: true)
        XCTAssertNil(model.pending)
        XCTAssertTrue(model.grace)
        XCTAssertEqual(model.message, "Legacy access on")
        model.setLegacy(false, expected: 8)
        exchange.reply(.owner, revision: 9, grace: false, available: true)
        XCTAssertTrue(model.grace)
        exchange.reply(.owner, revision: 9, grace: false, available: true)
        XCTAssertFalse(model.grace)
        XCTAssertTrue(model.legacyAvailable)
        XCTAssertNil(model.pending)
        XCTAssertEqual(model.message, "Legacy access off")
        XCTAssertEqual(exchange.requests.map(\.action.code), [1, 1, 2, 2, 7, 2, 7, 2])
        model.leaveForeground()
        XCTAssertFalse(model.legacyAvailable)
    }

    func testLostLegacyReplyRequiresReadbackAndNeverReplays() throws {
        let exchange = FakeExchange()
        let model = AccessModel(permission: TestBluetoothPermission()) { exchange }
        model.prepare()
        let phone = try XCTUnwrap(model.phone)
        let journal = PendingStore(scope: "v2.\(phone.request.gate.hex).\(phone.request.id.hex)")
        defer { try? journal.clear() }
        model.checkAccess()
        exchange.reply(.owner, grace: false, available: true)
        model.refreshDevices()
        exchange.reply(.owner, grace: false, available: true)
        model.setLegacy(true, expected: 7)
        exchange.cancel()
        XCTAssertEqual(try journal.load(), .legacy(true, 7))
        let reopened = AccessModel(permission: TestBluetoothPermission()) { exchange }
        reopened.prepare()
        reopened.checkAccess()
        exchange.reply(.owner, revision: 10, grace: false, available: false)
        exchange.reply(.owner, revision: 10, grace: false, available: false)
        XCTAssertFalse(reopened.legacyAvailable)
        XCTAssertEqual(reopened.pending, .legacy(true, 7))
        XCTAssertEqual(exchange.requests.map(\.action.code), [1, 2, 7, 1, 2])
        reopened.abandonManagementReminder()
        XCTAssertNil(reopened.pending)
    }

    func testOwnerGrantReadbackAndAmbiguousRevoke() throws {
        let exchange = FakeExchange()
        let model = AccessModel(permission: TestBluetoothPermission()) { exchange }
        model.prepare()
        let phone = try XCTUnwrap(model.phone)
        let journal = PendingStore(scope: "v2.\(phone.request.gate.hex).\(phone.request.id.hex)")
        defer { try? journal.clear() }
        let request = try JoinRequest(gate: phone.request.gate, certificate: certificate())
        let tenant = Tenant(id: request.id, label: "Alice", unit: "2B", enabled: true, generation: 8)
        model.checkAccess()
        exchange.reply(.owner)
        XCTAssertTrue(model.isOwner)
        XCTAssertFalse(model.canManage)
        model.refreshDevices()
        exchange.reply(.owner)
        model.draft = request
        model.grant(request, label: tenant.label, unit: tenant.unit)
        exchange.reply(.owner, revision: 8)
        XCTAssertEqual(model.pending, .change(request.id, .grant, 7))
        exchange.reply(.owner, revision: 8, devices: [tenant])
        XCTAssertNil(model.pending)
        XCTAssertEqual(model.roster, [tenant])
        XCTAssertTrue(model.grace)
        model.delete(tenant)
        exchange.cancel()
        XCTAssertEqual(model.pending, .change(request.id, .delete, 8))
        XCTAssertFalse(model.canManage)
        model.checkAccess()
        exchange.reply(.owner)
        exchange.reply(.owner, revision: 9, devices: [])
        XCTAssertNil(model.pending)
        XCTAssertTrue(model.roster.isEmpty)
        model.draft = try JoinRequest(text: request.text, gate: request.gate)
        model.grant(request, label: "Again", unit: "")
        exchange.reply(.owner, revision: 10)
        let again = Tenant(id: request.id, label: "Again", unit: "", enabled: true, generation: 10)
        exchange.reply(.owner, revision: 10, devices: [again])
        XCTAssertEqual(model.roster, [again])
        XCTAssertNil(model.pending)
        XCTAssertEqual(exchange.requests.map(\.action.code), [1, 2, 3, 2, 4, 1, 2, 3, 2])
    }
}
#endif

extension AccessTests {
    func testRosterPreservesNonbreakingSpacesAndRejectsControls() throws {
        let value = "\u{00a0}Alice\u{00a0}"
        XCTAssertEqual(try Tenant.field(" " + value + " ", unit: false), value)
        for invalid in ["   ", "\u{0001}", "\u{007f}", "\u{0085}", "\u{009f}"] {
            XCTAssertThrowsError(try Tenant.field(invalid, unit: false))
        }
        let controls = [0x061c, 0x200e, 0x200f] + Array(0x202a...0x202e) + Array(0x2066...0x2069)
        let joined = "👩‍💻"
        XCTAssertEqual(try Tenant.field(" " + joined + " ", unit: false), joined)
        let request = AccessRequest(.list(cursor: 0, revision: 0), gate: gate)
        var body = Data([3, 2]) + request.nonce + Data([0, 0, 0, 1, 0, 2, 0])
        body.put(UInt64(0x100000001))
        body += Data([255, 255, 1]) + gate + Data([1, 0, 0, 0, 1])
        func decode(_ label: String, _ unit: String) throws -> Tenant {
            var bytes = body
            for field in [label, unit] {
                bytes.append(UInt8(field.utf8.count))
                bytes.append(contentsOf: field.utf8)
            }
            var receiver = ReplyBuffer()
            guard let tenant = try receiver.append(Data([0, UInt8(bytes.count)]) + bytes, for: request)?.devices.first else {
                throw AccessError.invalid
            }
            return tenant
        }
        XCTAssertEqual(try decode(joined, value).unit, value)
        for scalar in controls {
            let text = "A" + String(UnicodeScalar(scalar)!) + "B"
            XCTAssertThrowsError(try Tenant.field(text, unit: false))
            XCTAssertThrowsError(try Tenant.field(text, unit: true))
            XCTAssertThrowsError(try decode(text, ""))
            XCTAssertThrowsError(try decode("Alice", text))
        }
        for spaced in [" Alice", "Alice ", " "] {
            XCTAssertThrowsError(try decode(spaced, ""))
            XCTAssertThrowsError(try decode("Alice", spaced))
        }
        body.append(UInt8(value.utf8.count))
        body.append(contentsOf: value.utf8)
        body.append(0)
        var buffer = ReplyBuffer()
        let receipt = try XCTUnwrap(buffer.append(Data([0, UInt8(body.count)]) + body, for: request))
        XCTAssertEqual(receipt.devices.first?.label, value)
        body[body.count - 2] = 255
        var invalid = ReplyBuffer()
        XCTAssertThrowsError(try invalid.append(Data([0, UInt8(body.count)]) + body, for: request))
    }
}

#if targetEnvironment(simulator)
extension AccessTests {
    func testRetiredOwnerGrantIsRefusedAndFormerOwnerCanAbandonUnresolvedChange() throws {
        let exchange = FakeExchange()
        let model = AccessModel(permission: TestBluetoothPermission()) { exchange }
        model.prepare()
        let phone = try XCTUnwrap(model.phone)
        let journal = PendingStore(scope: "v2.\(phone.request.gate.hex).\(phone.request.id.hex)")
        defer { try? journal.clear() }
        let request = try JoinRequest(gate: phone.request.gate, certificate: certificate())
        model.checkAccess()
        exchange.reply(.owner)
        model.refreshDevices()
        exchange.reply(.owner)
        model.draft = request
        model.grant(request, label: "Alice", unit: "")
        exchange.reply(.owner, result: .revoked)
        XCTAssertFalse(model.canRequestMovement)
        XCTAssertNil(model.draft)
        XCTAssertNil(model.pending)
        XCTAssertEqual(model.message, "Retired owner key")
        model.checkAccess()
        exchange.reply(.owner)
        model.refreshDevices()
        exchange.reply(.owner)
        model.draft = request
        model.grant(request, label: "Alice", unit: "")
        exchange.cancel()
        XCTAssertEqual(model.pending, .change(request.id, .grant, 7))
        XCTAssertFalse(model.canReplaceKey)
        model.checkAccess()
        exchange.reply(.none, result: .denied)
        model.abandonManagementReminder()
        XCTAssertNil(model.pending)
        XCTAssertNil(try journal.load())
        XCTAssertEqual(exchange.requests.map(\.action.code), [1, 2, 3, 1, 2, 3, 1])
    }
}
#endif

#if targetEnvironment(simulator)
private final class TestBluetoothPermission: BluetoothPermission {
    var authorization: CBManagerAuthorization = .allowedAlways
    var changed: (() -> Void)?
    var prompts = 0
    func request(_ changed: @escaping () -> Void) {
        prompts += 1
        self.changed = changed
    }
    func stop() { changed = nil }
}

extension AccessTests {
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

#if targetEnvironment(simulator)
import SwiftUI

extension AccessTests {
    @MainActor func testNewhavenScreensRenderWithBundledArtwork() async throws {
        XCTAssertNotNil(UIImage(named: "NewhavenGate"))
        XCTAssertNotNil(UIImage(named: "NewhavenMark"))
        let exchange = FakeExchange()
        let initial = AccessModel()
        initial.prepare()
        let phone = try XCTUnwrap(initial.phone)
        let scope = "v2.\(phone.request.gate.hex).\(phone.request.id.hex)"
        for suffix in [".last", ".role", ".grace"] {
            UserDefaults.standard.removeObject(forKey: scope + suffix)
        }
        defer { try? PendingStore(scope: scope).clear() }
        let model = AccessModel(permission: TestBluetoothPermission()) { exchange }
        model.prepare()
        let scene = try XCTUnwrap(UIApplication.shared.connectedScenes.first as? UIWindowScene)
        let window = UIWindow(windowScene: scene)
        let host = UIHostingController(rootView: AnyView(EmptyView()))
        window.rootViewController = host
        window.isHidden = false
        defer { window.isHidden = true }
        func capture(_ name: String, _ path: [GatePage], dark: Bool = false) async throws {
            window.overrideUserInterfaceStyle = dark ? .dark : .light
            host.rootView = AnyView(NewhavenView(path: path).environmentObject(model).id(name))
            // Let UIKit commit the appearance and SwiftUI layout before capturing native controls.
            await Task.yield()
            host.view.layoutIfNeeded()
            let image = UIGraphicsImageRenderer(bounds: window.bounds).image { _ in
                XCTAssertTrue(window.drawHierarchy(in: window.bounds, afterScreenUpdates: true))
            }
            let attachment = XCTAttachment(image: image)
            attachment.name = name
            attachment.lifetime = .keepAlways
            add(attachment)
        }
        try await capture("Join", [])
        try await capture("Code", [.code])
        model.checkAccess()
        exchange.reply(.owner, grace: false, available: true)
        try await capture("Ready", [])
        try await capture("Settings", [.settings])
        let tenant = Tenant(id: gate, label: "Alex’s iPhone", unit: "2", enabled: true, generation: 2)
        model.refreshDevices()
        exchange.reply(.owner, devices: [tenant], grace: false, available: true)
        let devices: [GatePage] = [.settings, .devices]
        try await capture("Devices", devices)
        try await capture("Add", devices + [.add])
        try await capture("Switch", devices + [.device(tenant.id)])
        try await capture("SwitchDark", devices + [.device(tenant.id)], dark: true)
        try await capture("ReadyDark", [], dark: true)
        model.setEnabled(false, for: tenant)
        try await capture("Updating", devices + [.device(tenant.id)])
        exchange.cancel()
        try await capture("Unconfirmed", devices + [.device(tenant.id)])
        model.checkAccess(includeDevices: true)
        exchange.reply(.owner, revision: 8, grace: false)
        let disabled = Tenant(id: gate, label: tenant.label, unit: tenant.unit, enabled: false, generation: 8)
        exchange.reply(.owner, revision: 8, devices: [disabled], grace: false)
        XCTAssertNil(model.pending)
        model.checkAccess()
        exchange.reply(.disabled, grace: false)
        try await capture("Disabled", [])
        model.checkAccess()
        exchange.reply(.tenant, grace: false)
        try await capture("TenantAdvanced", [.settings, .phone, .advanced])
        model.pedestrian()
        exchange.reply(.tenant, token: 0x100000002, grace: false)
        try await capture("Cooldown", [])
    }
}
#endif
