import CryptoKit
import Foundation
import Security

enum PhoneCertificate {
    static func issue(_ key: SecKey, commonName nameText: String) throws -> Data {
        guard let publicKey = SecKeyCopyPublicKey(key) else { throw GateSecurityError("Missing public key") }
        let algorithm = Data([0x30,0x0a,0x06,0x08,0x2a,0x86,0x48,0xce,0x3d,0x04,0x03,0x02])
        let commonName = Data([6,3,0x55,4,3]) + DER.field(12, Data(nameText.utf8))
        let name = DER.field(0x30, DER.field(0x31, DER.field(0x30, commonName)))
        let format = DateFormatter()
        format.locale = Locale(identifier: "en_US_POSIX")
        format.timeZone = TimeZone(secondsFromGMT: 0)
        format.dateFormat = "yyMMddHHmmss'Z'"
        func time(_ interval: TimeInterval) -> Data {
            DER.field(23, Data(format.string(from: Date(timeIntervalSinceNow: interval)).utf8))
        }
        let validity = DER.field(0x30, time(-3600) + time(365 * 86400))
        let info = try CertificateKey.publicInfo(publicKey)
        var serial = Data(SHA256.hash(data: info).prefix(16))
        serial[0] = (serial[0] & 0x7f) | 1
        let body = DER.field(0x30, DER.field(2, serial) + algorithm + name + validity + name + info)
        var error: Unmanaged<CFError>?
        guard let signature = SecKeyCreateSignature(key, .ecdsaSignatureMessageX962SHA256,
                                                    body as CFData, &error) as Data? else {
            throw error?.takeRetainedValue() as Error? ?? GateSecurityError("Signing failed")
        }
        return DER.field(0x30, body + algorithm + DER.field(3, Data([0]) + signature))
    }
}
