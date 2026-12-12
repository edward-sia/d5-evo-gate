import XCTest
import CoreBluetooth
import Security

@testable import NewhavenV2

class AccessTests: XCTestCase {
    let gate = Data(repeating: 0x42, count: 32)
    let requestID = UUID(uuidString: "00112233-4455-4677-8899-AABBCCDDEEFF")!

    func certificate() throws -> Data {
        let options: [CFString: Any] = [kSecAttrKeyType: kSecAttrKeyTypeECSECPrimeRandom,
                                        kSecAttrKeySizeInBits: 256]
        let key = try XCTUnwrap(SecKeyCreateRandomKey(options as CFDictionary, nil))
        return try PhoneCertificate.issue(key, commonName: "Test iPhone")
    }
}

#if targetEnvironment(simulator)
final class FakeExchange: AccessExchange {
    var requests = [AccessRequest]()
    var completion: ((Result<Receipt, Error>) -> Void)?

    func start(_ request: AccessRequest, trust: GateTrust, phone: DeviceIdentity,
               willSend: @escaping () throws -> Void,
               completion: @escaping (Result<Receipt, Error>) -> Void) {
        do {
            try willSend()
            requests.append(request)
            self.completion = completion
        } catch { completion(.failure(error)) }
    }

    func cancel() { completion?(.failure(AccessError("Disconnected"))) }

    func reply(_ role: AccessRole, result: AccessResult = .ok, revision: UInt32 = 7,
               devices: [Tenant] = [], token: UInt64 = 0x100000001, grace: Bool = true,
               available: Bool = false) {
        completion?(.success(Receipt(result: result, role: role, revision: revision, grace: grace,
                                     devices: devices, next: nil,
                                     pedToken: result == .ok && role.canMove ? token : 0,
                                     legacyAvailable: available)))
    }
}

final class TestBluetoothPermission: BluetoothPermission {
    var authorization: CBManagerAuthorization = .allowedAlways
    var changed: (() -> Void)?
    var prompts = 0
    func request(_ changed: @escaping () -> Void) {
        prompts += 1
        self.changed = changed
    }
    func stop() { changed = nil }
}
#endif
