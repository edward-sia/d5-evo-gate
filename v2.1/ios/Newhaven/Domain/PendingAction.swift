import Foundation

enum PendingAction: Codable, Equatable {
    enum Change: String, Codable { case grant, enable, disable, delete }

    case movement
    case grant(Data)
    case revoke(Data)
    case change(Data, Change, UInt32)
    case legacy(Bool, UInt32)

    init?(_ action: AccessAction) {
        switch action {
        case .pedestrian: self = .movement
        case .grant(let request, _, _, let revision): self = .change(request.id, .grant, revision)
        case .delete(let id, let revision): self = .change(id, .delete, revision)
        case .setLegacy(let enabled, let revision): self = .legacy(enabled, revision)
        case .setEnabled(let id, let enabled, let revision):
            self = .change(id, enabled ? .enable : .disable, revision)
        default: return nil
        }
    }

    var warning: String {
        switch self {
        case .movement: return "Pedestrian request unconfirmed. Check the gate before making another request."
        case .grant(let id), .revoke(let id): return "Earlier change unconfirmed · \(id.shortID)"
        case .legacy: return "Legacy access unconfirmed · Older apps may still work"
        case .change(let id, let operation, _):
            return "\(operation.rawValue.capitalized) unconfirmed · \(id.shortID)"
        }
    }

    func readback(_ devices: [Tenant], revision: UInt32, legacy: Bool? = nil) -> String? {
        if case let .legacy(desired, expected) = self {
            guard legacy == desired, revision == expected || (expected < .max && revision == expected + 1)
            else { return nil }
            return desired ? "Legacy access on" : "Legacy access off"
        }
        guard case let .change(id, operation, expected) = self,
              expected < .max, revision == expected + 1 else { return nil }
        let device = devices.first { $0.id == id }
        if operation == .delete { return device == nil ? "Device absent" : nil }
        guard let device, device.generation == revision,
              device.enabled == (operation != .disable) else { return nil }
        return device.state
    }
}
