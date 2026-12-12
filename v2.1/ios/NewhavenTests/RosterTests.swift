import XCTest

@testable import NewhavenV2

final class RosterTests: AccessTests {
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
