import CryptoKit
import Foundation
import Security

enum PhoneCertificate {
    private static func field(_ tag: UInt8, _ bytes: Data) -> Data {
        precondition(bytes.count <= 65535)
        let size = bytes.count
        let length: [UInt8]
        if size < 128 { length = [UInt8(size)] }
        else if size < 256 { length = [0x81, UInt8(size)] }
        else { length = [0x82, UInt8(size >> 8), UInt8(truncatingIfNeeded: size)] }
        return Data([tag] + length) + bytes
    }

    static func publicInfo(_ key: SecKey) throws -> Data {
        guard let point = SecKeyCopyExternalRepresentation(key, nil) as Data?,
              point.count == 65, point.first == 4 else { throw GateSecurityError("Expected a P-256 key") }
        let algorithm = Data([0x30,0x13,0x06,0x07,0x2a,0x86,0x48,0xce,0x3d,0x02,0x01,
                              0x06,0x08,0x2a,0x86,0x48,0xce,0x3d,0x03,0x01,0x07])
        return field(0x30, algorithm + field(3, Data([0]) + point))
    }

    static func issue(_ key: SecKey, commonName nameText: String) throws -> Data {
        guard let publicKey = SecKeyCopyPublicKey(key) else { throw GateSecurityError("Missing public key") }
        let algorithm = Data([0x30,0x0a,0x06,0x08,0x2a,0x86,0x48,0xce,0x3d,0x04,0x03,0x02])
        let commonName = Data([6,3,0x55,4,3]) + field(12, Data(nameText.utf8))
        let name = field(0x30, field(0x31, field(0x30, commonName)))
        let format = DateFormatter()
        format.locale = Locale(identifier: "en_US_POSIX")
        format.timeZone = TimeZone(secondsFromGMT: 0)
        format.dateFormat = "yyMMddHHmmss'Z'"
        func time(_ interval: TimeInterval) -> Data {
            field(23, Data(format.string(from: Date(timeIntervalSinceNow: interval)).utf8))
        }
        let validity = field(0x30, time(-3600) + time(365 * 86400))
        let info = try publicInfo(publicKey)
        var serial = Data(SHA256.hash(data: info).prefix(16))
        serial[0] = (serial[0] & 0x7f) | 1
        let body = field(0x30, field(2, serial) + algorithm + name + validity + name + info)
        var error: Unmanaged<CFError>?
        guard let signature = SecKeyCreateSignature(key, .ecdsaSignatureMessageX962SHA256,
                                                    body as CFData, &error) as Data? else {
            throw error?.takeRetainedValue() as Error? ?? GateSecurityError("Signing failed")
        }
        return field(0x30, body + algorithm + field(3, Data([0]) + signature))
    }
}
