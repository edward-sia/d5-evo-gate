import Foundation

struct AccessError: LocalizedError {
    let message: String
    init(_ message: String) { self.message = message }
    var errorDescription: String? { message }
    static let invalid = AccessError("The gate sent an invalid or mismatched reply. Reconnect and check access.")
}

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
