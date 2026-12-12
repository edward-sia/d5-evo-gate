import Foundation

struct AccessHistory {
    let defaults: UserDefaults = .standard

    func role(for key: String, fallback lastConfirmed: String?) -> AccessRole? {
        if let number = defaults.object(forKey: key + ".role") as? NSNumber {
            return AccessRole(rawValue: number.uint8Value)
        }
        switch lastConfirmed?.components(separatedBy: " · ").first {
        case "Owner access": return .owner
        case "Pedestrian access": return .tenant
        case "Access disabled": return .disabled
        case "Access unavailable": return AccessRole.none
        default: return nil
        }
    }

    func lastConfirmation(for key: String) -> String? {
        defaults.string(forKey: key + ".last")
    }

    func grace(for key: String) -> Bool {
        defaults.bool(forKey: key + ".grace")
    }

    func saveRole(_ role: AccessRole, for scope: String) {
        defaults.set(role.rawValue, forKey: scope + ".role")
    }

    func saveConfirmation(_ confirmation: String?, for scope: String) {
        defaults.set(confirmation, forKey: scope + ".last")
    }

    func saveGrace(_ enabled: Bool, for scope: String) {
        defaults.set(enabled, forKey: scope + ".grace")
    }
}
