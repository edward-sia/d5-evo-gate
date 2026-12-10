import CryptoKit
import Foundation
import Security

struct AccessError: LocalizedError {
    let message: String
    init(_ message: String) { self.message = message }
    var errorDescription: String? { message }
    static let invalid = AccessError("The gate sent an invalid or mismatched reply. Reconnect and check access.")
}

extension Data {
    var hex: String { map { String(format: "%02x", $0) }.joined() }
    var shortID: String { String(hex.prefix(12)).uppercased() }

    mutating func put<T: FixedWidthInteger>(_ value: T) {
        var big = value.bigEndian
        Swift.withUnsafeBytes(of: &big) { append(contentsOf: $0) }
    }
}

struct GateTrust {
    let root: Data
    let leaf: Data
    let name: String
    let id: Data

    static func id(for certificate: Data) throws -> Data {
        guard let cert = SecCertificateCreateWithData(nil, certificate as CFData),
              SecCertificateCopyData(cert) as Data == certificate,
              let key = SecCertificateCopyKey(cert),
              let attributes = SecKeyCopyAttributes(key) as? [CFString: Any],
              attributes[kSecAttrKeyType] as? String == kSecAttrKeyTypeECSECPrimeRandom as String,
              attributes[kSecAttrKeySizeInBits] as? Int == 256
        else { throw AccessError("A valid P-256 certificate is required.") }
        return Data(SHA256.hash(data: try PhoneCertificate.publicInfo(key)))
    }

    init(root: Data, leaf: Data, name: String, pin: String) throws {
        id = try Self.id(for: leaf)
        guard SecCertificateCreateWithData(nil, root as CFData) != nil,
              pin == id.hex, !name.isEmpty, name.utf8.count <= 253,
              name.range(of: #"^[a-zA-Z0-9.-]+$"#, options: .regularExpression) != nil else {
            throw AccessError("This build has invalid gate settings. Ask the owner for the correct app.")
        }
        self.root = root
        self.leaf = leaf
        self.name = name
    }

    static func load() throws -> Self {
        func file(_ name: String) throws -> Data {
            guard let url = Bundle.main.url(forResource: name, withExtension: nil) else {
                throw AccessError("Missing gate configuration. Ask the owner for the correct app.")
            }
            return try Data(contentsOf: url)
        }
        func text(_ name: String) throws -> String {
            String(decoding: try file(name), as: UTF8.self).trimmingCharacters(in: .whitespacesAndNewlines)
        }
        return try Self(root: file("root.der"), leaf: file("gate.der"),
                        name: text("server-name.txt"), pin: text("pin.hex"))
    }
}

struct JoinRequest: Equatable, Identifiable {
    let gate: Data
    let certificate: Data
    let id: Data
    var shortID: String { id.shortID }

    init(gate: Data, certificate: Data) throws {
        guard gate.count == 32, (1...768).contains(certificate.count),
              let cert = SecCertificateCreateWithData(nil, certificate as CFData),
              let issuer = SecCertificateCopyNormalizedIssuerSequence(cert),
              let subject = SecCertificateCopyNormalizedSubjectSequence(cert),
              issuer as Data == subject as Data else {
            throw AccessError("The request has an invalid phone certificate.")
        }
        self.gate = gate
        self.certificate = certificate
        id = try GateTrust.id(for: certificate)
    }

    var text: String {
        "D5V2." + (gate + certificate).base64EncodedString()
            .replacingOccurrences(of: "+", with: "-")
            .replacingOccurrences(of: "/", with: "_")
            .replacingOccurrences(of: "=", with: "")
    }

    init(text: String, gate: Data) throws {
        let malformed = AccessError("This image does not contain a valid Newhaven request.")
        guard text.hasPrefix("D5V2."), text.utf8.count <= 1072 else { throw malformed }
        let raw = text.dropFirst(5).replacingOccurrences(of: "-", with: "+").replacingOccurrences(of: "_", with: "/")
        let padding = String(repeating: "=", count: (4 - raw.utf8.count % 4) % 4)
        guard let bytes = Data(base64Encoded: raw + padding), bytes.count > 32 else { throw malformed }
        guard bytes.prefix(32) == gate else { throw AccessError("This request is for a different gate.") }
        try self.init(gate: gate, certificate: Data(bytes.dropFirst(32)))
        guard self.text == text else { throw malformed }
    }
}

struct Tenant: Equatable, Identifiable {
    static let capacity = 16
    let id: Data
    let label: String
    let unit: String
    let enabled: Bool
    let generation: UInt32

    var state: String { enabled ? "Enabled" : "Disabled" }
    var displayName: String { unit.isEmpty ? label : "\(label) · \(unit)" }

    static func field(_ text: String, unit: Bool) throws -> String {
        let trimmed = text.trimmingCharacters(in: CharacterSet(charactersIn: " "))
        let maxBytes = unit ? 24 : 48
        guard (unit || !trimmed.isEmpty), trimmed.utf8.count <= maxBytes,
              !text.unicodeScalars.contains(where: { scalar in
                  switch scalar.value {
                  case 0...31, 127...159, 0x061c, 0x200e, 0x200f, 0x202a...0x202e, 0x2066...0x2069:
                      return true
                  default: return false
                  }
              }) else {
            throw AccessError(unit ? "Unit must fit in 24 UTF-8 bytes and contain no control characters."
                                   : "Enter a name of up to 48 UTF-8 bytes without control characters.")
        }
        return trimmed
    }
}

enum AccessRole: UInt8 {
    case none, tenant, owner, disabled
    var canMove: Bool { self == .tenant || self == .owner }
}

// High half identifies the grant. Low half identifies its next movement.
private func validToken(_ token: UInt64) -> Bool {
    token >> 32 != 0 && UInt32(truncatingIfNeeded: token) != 0
}
enum AccessResult: UInt8 {
    case ok, denied, stale, invalid, full, revoked, busy, storage, conflict

    var message: String {
        switch self {
        case .ok: return "Confirmed."
        case .denied: return "Access unavailable · Ask owner"
        case .stale: return "Access changed · Check access"
        case .invalid: return "The gate rejected this request. Check its details."
        case .full: return "Capacity reached"
        case .revoked: return "Retired owner key"
        case .busy: return "The gate is busy. Wait before making another request."
        case .storage: return "The gate could not verify its saved permissions. Contact the owner."
        case .conflict: return "This request conflicts with the saved state. Refresh the list."
        }
    }
}

enum AccessAction {
    case status, list(cursor: UInt16, revision: UInt32), grant(JoinRequest, String, String, UInt32)
    case delete(Data, UInt32), pedestrian(UInt64), setEnabled(Data, Bool, UInt32), setLegacy(Bool, UInt32)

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

struct Receipt {
    let result: AccessResult
    let role: AccessRole
    let revision: UInt32
    let grace: Bool
    let devices: [Tenant]
    let next: UInt16?
    let pedToken: UInt64
    let legacyAvailable: Bool
}

struct ReplyBuffer {
    private var data = Data()

    mutating func append(_ chunk: Data, for request: AccessRequest) throws -> Receipt? {
        guard !chunk.isEmpty, chunk.count <= 4098 - data.count else { throw AccessError.invalid }
        data.append(chunk)
        guard data.count >= 2 else { return nil }
        let length = Int(data[0]) << 8 | Int(data[1])
        guard (25...4096).contains(length), data.count <= length + 2 else { throw AccessError.invalid }
        // Wait for the version byte before rejecting the shorter v2 reply header.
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
