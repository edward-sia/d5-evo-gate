import Foundation

extension Data {
    mutating func put<T: FixedWidthInteger>(_ value: T) {
        var big = value.bigEndian
        Swift.withUnsafeBytes(of: &big) { append(contentsOf: $0) }
    }
}

private func validToken(_ token: UInt64) -> Bool {
    token >> 32 != 0 && UInt32(truncatingIfNeeded: token) != 0
}

extension AccessAction {
    var code: UInt8 {
        switch self {
        case .status: return 1
        case .list: return 2
        case .grant: return 3
        case .delete: return 4
        case .pedestrian: return 5
        case .setEnabled: return 6
        case .setLegacy: return 7
        }
    }

    var revision: UInt32 {
        switch self {
        case .list(_, let revision), .grant(_, _, _, let revision), .delete(_, let revision),
             .setEnabled(_, _, let revision), .setLegacy(_, let revision): return revision
        case .status, .pedestrian: return 0
        }
    }
}

struct AccessRequest {
    let action: AccessAction
    let gate: Data
    let id: UUID

    init(_ action: AccessAction, gate: Data, id: UUID = UUID()) {
        self.action = action
        self.gate = gate
        self.id = id
    }

    var nonce: Data { withUnsafeBytes(of: id.uuid) { Data($0) } }

    func frame() throws -> Data {
        guard gate.count == 32 else { throw AccessError.invalid }
        guard nonce.contains(where: { $0 != 0 }) else { throw AccessError.invalid }
        var body = Data([3, action.code]) + nonce
        body.put(action.revision)
        body.append(gate)
        switch action {
        case .status: break
        case .pedestrian(let token):
            guard validToken(token), UInt32(truncatingIfNeeded: token) != .max else { throw AccessError.invalid }
            body.put(token)
        case .list(let cursor, let revision):
            guard Int(cursor) < Tenant.capacity, cursor == 0 ? revision == 0 : revision != 0 else { throw AccessError.invalid }
            body.put(cursor)
        case .grant(let request, let label, let unit, _):
            guard action.revision != 0 else { throw AccessError.invalid }
            guard request.gate == gate else { throw AccessError("Wrong gate.") }
            body.put(UInt16(request.certificate.count))
            body.append(request.certificate)
            for text in [try Tenant.field(label, unit: false), try Tenant.field(unit, unit: true)] {
                body.append(UInt8(text.utf8.count))
                body.append(contentsOf: text.utf8)
            }
        case .setLegacy(let enabled, let revision):
            guard revision > 0 else { throw AccessError.invalid }
            body.append(enabled ? 1 : 0)
        case .delete(let id, _), .setEnabled(let id, _, _):
            guard action.revision != 0, id.count == 32, id.contains(where: { $0 != 0 }) else {
                throw AccessError.invalid
            }
            body.append(id)
            if case .setEnabled(_, let enabled, _) = action { body.append(enabled ? 1 : 0) }
        }
        var result = Data()
        result.put(UInt16(body.count))
        result.append(body)
        return result
    }
}

private struct Reader {
    var bytes: Data

    mutating func take(_ count: Int) throws -> Data {
        guard bytes.count >= count else { throw AccessError.invalid }
        defer { bytes.removeFirst(count) }
        return Data(bytes.prefix(count))
    }

    mutating func number<T: FixedWidthInteger>() throws -> T {
        try take(MemoryLayout<T>.size).reduce(0) { ($0 << 8) | T($1) }
    }

    mutating func field(unit: Bool) throws -> String {
        let length: UInt8 = try number()
        guard length <= (unit ? 24 : 48),
              let string = String(data: try take(Int(length)), encoding: .utf8) else { throw AccessError.invalid }
        let canonical = try Tenant.field(string, unit: unit)
        guard canonical.utf8.elementsEqual(string.utf8) else { throw AccessError.invalid }
        return canonical
    }
}

struct ReplyBuffer {
    private var data = Data()

    mutating func append(_ chunk: Data, for request: AccessRequest) throws -> Receipt? {
        guard !chunk.isEmpty, chunk.count <= 4098 - data.count else { throw AccessError.invalid }
        data.append(chunk)
        guard data.count >= 2 else { return nil }
        let length = Int(data[0]) << 8 | Int(data[1])
        guard (25...4096).contains(length), data.count <= length + 2 else { throw AccessError.invalid }
        guard data.count >= 3 else { return nil }
        guard data[2] == 3 else { throw AccessError("Update required") }
        guard length >= 33 else { throw AccessError.invalid }
        guard data.count == length + 2 else { return nil }
        var reader = Reader(bytes: Data(data.dropFirst(2)))
        guard try reader.take(2) == Data([3, request.action.code]),
              try reader.take(16) == request.nonce else { throw AccessError.invalid }
        let revision: UInt32 = try reader.number()
        guard let result = AccessResult(rawValue: try reader.number()),
              let role = AccessRole(rawValue: try reader.number()) else { throw AccessError.invalid }
        let flags: UInt8 = try reader.number()
        let token: UInt64 = try reader.number()
        let legacyAvailable = flags & 2 != 0
        guard flags <= 3, !legacyAvailable || role == .owner else { throw AccessError.invalid }
        if result == .ok && role.canMove {
            guard validToken(token), token >> 32 <= UInt64(revision) else { throw AccessError.invalid }
        } else if token != 0 { throw AccessError.invalid }

        var devices = [Tenant]()
        var next: UInt16?
        if result == .ok {
            let expected = request.action.revision
            let advanced = expected > 0 && expected < .max && revision == expected + 1
            switch request.action {
            case .status:
                guard role != .none, revision != 0 else { throw AccessError.invalid }
            case .pedestrian(let sent):
                guard role.canMove, sent >> 32 == token >> 32, token == sent &+ 1 else {
                    throw AccessError.invalid
                }
            case .grant(let enrollment, _, _, _):
                guard role == .owner, advanced, try reader.take(32) == enrollment.id else { throw AccessError.invalid }
            case .delete:
                guard role == .owner, advanced else { throw AccessError.invalid }
            case .setEnabled, .setLegacy:
                guard role == .owner, advanced || (expected > 0 && revision == expected) else {
                    throw AccessError.invalid
                }
            case .list(let cursor, let expected):
                guard role == .owner, (cursor == 0 || revision == expected) else { throw AccessError.invalid }
                let following: UInt16 = try reader.number()
                let count: UInt8 = try reader.number()
                let end = Int(cursor) + Int(count)
                guard count <= 4, end <= Tenant.capacity, cursor == 0 || count > 0 else { throw AccessError.invalid }
                if following != UInt16.max {
                    guard Int(following) == end, end < Tenant.capacity, count > 0 else { throw AccessError.invalid }
                    next = following
                }
                for _ in 0..<count {
                    let id = try reader.take(32)
                    let flag: UInt8 = try reader.number()
                    let generation: UInt32 = try reader.number()
                    guard id.contains(where: { $0 != 0 }), flag <= 1, generation > 0,
                          generation <= revision else { throw AccessError.invalid }
                    let label = try reader.field(unit: false)
                    let unit = try reader.field(unit: true)
                    devices.append(Tenant(id: id, label: label, unit: unit, enabled: flag == 1, generation: generation))
                }
                guard Set(devices.map(\.id)).count == devices.count else { throw AccessError.invalid }
            }
        }
        guard reader.bytes.isEmpty else { throw AccessError.invalid }
        return Receipt(result: result, role: role, revision: revision, grace: flags & 1 != 0,
                       devices: devices, next: next, pedToken: token, legacyAvailable: legacyAvailable)
    }
}
