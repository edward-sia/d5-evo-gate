import CoreBluetooth
import SwiftUI

@main struct NavigationHost: App {
    @StateObject private var model: AccessModel

    init() {
        let exchange = NavigationExchange()
        _model = StateObject(wrappedValue: AccessModel(permission: exchange) { exchange })
    }

    var body: some Scene {
        WindowGroup {
            NewhavenView()
                .environmentObject(model)
                .onAppear { model.prepare() }
        }
    }
}

private final class NavigationExchange: BluetoothPermission, AccessExchange {
    let authorization: CBManagerAuthorization = .allowedAlways
    private let role: AccessRole
    private var hasReadRoster = false

    init() {
        switch ProcessInfo.processInfo.environment["TEST_ROLE"] {
        case "owner": role = .owner
        case "tenant": role = .tenant
        case "disabled": role = .disabled
        default: preconditionFailure("Missing test role")
        }
    }

    func request(_ changed: @escaping () -> Void) { changed() }
    func stop() {}
    func cancel() {}

    func start(_ request: AccessRequest, trust: GateTrust, phone: DeviceIdentity,
               willSend: @escaping () throws -> Void,
               completion: @escaping (Result<Receipt, Error>) -> Void) {
        var devices: [Tenant] = []
        var revision: UInt32 = 7
        switch request.action {
        case .status: break
        case .list(cursor: 0, revision: 0) where role == .owner:
            devices = [Tenant(id: Data(repeating: 1, count: 32), label: "Alex", unit: "2",
                              enabled: true, generation: 2)]
            if hasReadRoster {
                revision = 8
                devices.append(Tenant(id: Data(repeating: 2, count: 32), label: "Sam", unit: "5",
                                      enabled: true, generation: revision))
            }
            hasReadRoster = true
        default: preconditionFailure("Unexpected operation during navigation")
        }
        completion(Result {
            try willSend()
            return Receipt(result: .ok, role: role, revision: revision, grace: false, devices: devices,
                           next: nil, pedToken: role.canMove ? 0x100000001 : 0, legacyAvailable: role == .owner)
        })
    }
}
