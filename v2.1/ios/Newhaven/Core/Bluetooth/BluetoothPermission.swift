import Foundation
import CoreBluetooth

protocol BluetoothPermission: AnyObject {
    var authorization: CBManagerAuthorization { get }
    func request(_ changed: @escaping () -> Void)
    func stop()
}

final class PhoneBluetoothPermission: NSObject, BluetoothPermission, CBCentralManagerDelegate {
    var authorization: CBManagerAuthorization { CBManager.authorization }
    private var central: CBCentralManager?
    private var changed: (() -> Void)?

    func request(_ changed: @escaping () -> Void) {
        self.changed = changed
        central = CBCentralManager(delegate: self, queue: .main)
    }

    func centralManagerDidUpdateState(_ central: CBCentralManager) {
        guard central === self.central else { return }
        changed?()
    }

    func stop() {
        central?.delegate = nil
        central = nil
        changed = nil
    }
}
