import Foundation

extension Data {
    var hex: String { map { String(format: "%02x", $0) }.joined() }
    var shortID: String { String(hex.prefix(12)).uppercased() }
}

struct Tenant: Equatable, Identifiable {
    static let capacity = 16
    let id: Data
    let label: String
    let unit: String
    let enabled: Bool
    let generation: UInt32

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

enum AccessResult: UInt8 {
    case ok, denied, stale, invalid, full, revoked, busy, storage, conflict
}

enum AccessAction {
    case status, list(cursor: UInt16, revision: UInt32), grant(JoinRequest, String, String, UInt32)
    case delete(Data, UInt32), pedestrian(UInt64), setEnabled(Data, Bool, UInt32), setLegacy(Bool, UInt32)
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
