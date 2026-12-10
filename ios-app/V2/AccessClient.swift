import Foundation
import CoreBluetooth

// Ask only after Check access. No scan or TLS session starts during the prompt.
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

protocol AccessExchange: AnyObject {
    func start(_ request: AccessRequest, trust: GateTrust, phone: DeviceIdentity,
               willSend: @escaping () throws -> Void,
               completion: @escaping (Result<Receipt, Error>) -> Void)
    func cancel()
}

// Each operation gets a fresh, pinned mutual TLS session. An operation can
// be sent only once. The caller records ambiguity before handing bytes to TLS.
final class AccessClient: AccessExchange {
    private let link = BluetoothLink(limit: 244)
    private var tls: GateTLS?
    private var receiver = ReplyBuffer()
    private var timeout: Timer?
    private var completion: ((Result<Receipt, Error>) -> Void)?
    private var sent = false

    static func failureMessage(for action: AccessAction, detail: String,
                               authorization: CBManagerAuthorization) -> String {
        if authorization == .denied { return "Allow Bluetooth in Settings" }
        if authorization == .restricted { return "Bluetooth restricted" }
        if detail == "Wrong gate pin" || detail == "Gate certificate validation failed" {
            return "Gate identity mismatch"
        }
        if detail.hasPrefix("Mac Bluetooth is unavailable") { return "Check Bluetooth" }
        if case .status = action { return "Access unconfirmed · Ask owner" }
        return "Connection lost"
    }

    func start(_ request: AccessRequest, trust: GateTrust, phone: DeviceIdentity,
               willSend: @escaping () throws -> Void,
               completion: @escaping (Result<Receipt, Error>) -> Void) {
        self.completion = completion
        do {
            let bytes = try request.frame()
            let session = try GateTLS(identity: phone.signingIdentity, serverName: trust.name,
                                      root: trust.root, pinnedLeaf: trust.leaf)
            tls = session
            link.onReceive = { [weak session] in session?.receive($0) }
            let failed: (String) -> Void = { [weak self] detail in
                let message = Self.failureMessage(for: request.action, detail: detail,
                                                  authorization: CBManager.authorization)
                self?.finish(.failure(AccessError(message)))
            }
            link.onError = failed
            session.onError = failed
            session.onCiphertext = { [weak link] in link?.enqueue($0) }
            session.onAuthenticated = { [weak self] in
                guard let self, self.completion != nil, !self.sent else { return }
                do {
                    try willSend()
                    self.sent = true
                    self.tls?.send(bytes)
                } catch { self.finish(.failure(error)) }
            }
            session.onPlaintext = { [weak self] chunk in
                guard let self, self.sent else { return }
                do {
                    if let receipt = try self.receiver.append(chunk, for: request) {
                        self.finish(.success(receipt))
                    }
                } catch { self.finish(.failure(error)) }
            }
            try session.start()
            link.start()
            timeout = Timer.scheduledTimer(withTimeInterval: 95, repeats: false) { [weak self] _ in
                self?.finish(.failure(AccessError("No reply · Move closer")))
            }
        } catch { finish(.failure(error)) }
    }

    func cancel() { finish(.failure(AccessError("Cancelled"))) }

    private func finish(_ result: Result<Receipt, Error>) {
        guard let callback = completion else { return }
        completion = nil
        timeout?.invalidate()
        timeout = nil
        tls?.stop()
        tls = nil
        link.stop()
        callback(result)
    }
}
