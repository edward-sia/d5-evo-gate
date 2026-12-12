import CoreBluetooth
import Foundation

struct ConnectionFailure: Error {
    let detail: String
    let authorization: CBManagerAuthorization
}

protocol AccessExchange: AnyObject {
    func start(_ request: AccessRequest, trust: GateTrust, phone: DeviceIdentity,
               willSend: @escaping () throws -> Void,
               completion: @escaping (Result<Receipt, Error>) -> Void)
    func cancel()
}

final class AccessClient: AccessExchange {
    private let link = BluetoothLink()
    private var tls: GateTLS?
    private var receiver = ReplyBuffer()
    private var timeout: Timer?
    private var completion: ((Result<Receipt, Error>) -> Void)?
    private var sent = false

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
                let failure = ConnectionFailure(detail: detail, authorization: CBManager.authorization)
                self?.finish(.failure(failure))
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
