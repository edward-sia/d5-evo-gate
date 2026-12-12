import XCTest

@testable import NewhavenV2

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

final class WireTests: AccessTests {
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
