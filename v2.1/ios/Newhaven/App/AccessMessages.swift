import CoreBluetooth
import Foundation

extension AccessResult {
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

extension Tenant {
    var state: String { enabled ? "Enabled" : "Disabled" }
    var displayName: String { unit.isEmpty ? label : "\(label) · \(unit)" }
}

extension PendingAction {
    var warning: String {
        switch self {
        case .movement: return "Pedestrian request unconfirmed. Check the gate before making another request."
        case .grant(let id), .revoke(let id): return "Earlier change unconfirmed · \(id.shortID)"
        case .legacy: return "Legacy access unconfirmed · Older apps may still work"
        case .change(let id, let operation, _):
            return "\(operation.rawValue.capitalized) unconfirmed · \(id.shortID)"
        }
    }
}

extension PendingAction.Outcome {
    var message: String {
        switch self {
        case .legacy(let on): on ? "Legacy access on" : "Legacy access off"
        case .absent: "Device absent"
        case .enabled(let enabled): enabled ? "Enabled" : "Disabled"
        }
    }
}

extension ConnectionFailure {
    func message(for action: AccessAction) -> String {
        if authorization == .denied { return "Allow Bluetooth in Settings" }
        if authorization == .restricted { return "Bluetooth restricted" }
        if detail == "Wrong gate pin" || detail == "Gate certificate validation failed" {
            return "Gate identity mismatch"
        }
        if detail.hasPrefix("Mac Bluetooth is unavailable") { return "Check Bluetooth" }
        if case .status = action { return "Access unconfirmed · Ask owner" }
        return "Connection lost"
    }
}
