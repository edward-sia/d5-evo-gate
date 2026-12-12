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

    enum Outcome: Equatable { case legacy(Bool), absent, enabled(Bool) }

    func readback(_ devices: [Tenant], revision: UInt32, legacy: Bool? = nil) -> Outcome? {
        if case let .legacy(desired, expected) = self {
            guard legacy == desired, revision == expected || (expected < .max && revision == expected + 1)
            else { return nil }
            return .legacy(desired)
        }
        guard case let .change(id, operation, expected) = self,
              expected < .max, revision == expected + 1 else { return nil }
        let device = devices.first { $0.id == id }
        if operation == .delete { return device == nil ? .absent : nil }
        guard let device, device.generation == revision,
              device.enabled == (operation != .disable) else { return nil }
        return .enabled(device.enabled)
    }
}
