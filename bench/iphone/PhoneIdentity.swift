import CryptoKit
import Foundation
import Security

// Wrap the enclave public key in a self-issued X.509 leaf for SecIdentity.
// Only this fixed P-256 certificate format is emitted. Security signs the exact
// TBSCertificate bytes and the operator selects the resulting public leaf.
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
              point.count == 65, point.first == 4 else { throw BenchError("Expected a P-256 key") }
        // id-ecPublicKey and prime256v1, followed by the uncompressed point.
        let algorithm = Data([0x30,0x13,0x06,0x07,0x2a,0x86,0x48,0xce,0x3d,0x02,0x01,
                              0x06,0x08,0x2a,0x86,0x48,0xce,0x3d,0x03,0x01,0x07])
        return field(0x30, algorithm + field(3, Data([0]) + point))
    }

    static func issue(_ key: SecKey, commonName nameText: String = "D5 Bench iPhone") throws -> Data {
        guard let publicKey = SecKeyCopyPublicKey(key) else { throw BenchError("Missing public key") }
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
        // X.509 v1 leaf with issuer equal to subject, accepted only by exact DER.
        let body = field(0x30, field(2, serial) + algorithm + name + validity + name + info)
        var error: Unmanaged<CFError>?
        guard let signature = SecKeyCreateSignature(key, .ecdsaSignatureMessageX962SHA256,
                                                    body as CFData, &error) as Data? else {
            throw error?.takeRetainedValue() as Error? ?? BenchError("Signing failed")
        }
        return field(0x30, body + algorithm + field(3, Data([0]) + signature))
    }
}

struct PhoneIdentity {
    let identity: SecIdentity
    let fingerprint: String
    let publicFile: URL

    private static let tag = Data("com.newhaven.gate.bench.signing.v1".utf8)

    private static func signingKey() throws -> SecKey {
        let query: [CFString: Any] = [
            kSecClass: kSecClassKey, kSecAttrApplicationTag: tag,
            kSecAttrKeyType: kSecAttrKeyTypeECSECPrimeRandom, kSecAttrKeyClass: kSecAttrKeyClassPrivate,
            kSecAttrTokenID: kSecAttrTokenIDSecureEnclave, kSecReturnRef: true
        ]
        var found: CFTypeRef?
        let status = SecItemCopyMatching(query as CFDictionary, &found)
        if status == errSecSuccess { return found as! SecKey }
        guard status == errSecItemNotFound else { throw BenchError("Keychain lookup failed (\(status))") }
        var error: Unmanaged<CFError>?
        guard let access = SecAccessControlCreateWithFlags(nil, kSecAttrAccessibleWhenUnlockedThisDeviceOnly,
                                                            .privateKeyUsage, &error) else {
            throw BenchError("Device-only key protection unavailable")
        }
        let options: [CFString: Any] = [
            kSecAttrKeyType: kSecAttrKeyTypeECSECPrimeRandom, kSecAttrKeySizeInBits: 256,
            kSecAttrTokenID: kSecAttrTokenIDSecureEnclave,
            kSecPrivateKeyAttrs: [kSecAttrIsPermanent: true, kSecAttrApplicationTag: tag,
                                 kSecAttrAccessControl: access] as [CFString: Any]
        ]
        guard let key = SecKeyCreateRandomKey(options as CFDictionary, &error) else {
            throw BenchError("Secure Enclave key unavailable. Use an unlocked physical iPhone.")
        }
        return key
    }

    private static func find(_ info: Data) throws -> (SecIdentity, Data)? {
        let query: [CFString: Any] = [kSecClass: kSecClassIdentity, kSecReturnRef: true,
                                      kSecMatchLimit: kSecMatchLimitAll]
        var found: CFTypeRef?
        let status = SecItemCopyMatching(query as CFDictionary, &found)
        if status == errSecItemNotFound { return nil }
        try check(status, "Identity lookup")
        for identity in found as? [SecIdentity] ?? [] {
            var leaf: SecCertificate?
            try check(SecIdentityCopyCertificate(identity, &leaf), "Certificate lookup")
            if let leaf, let key = SecCertificateCopyKey(leaf), try PhoneCertificate.publicInfo(key) == info {
                return (identity, SecCertificateCopyData(leaf) as Data)
            }
        }
        return nil
    }

    static func load() throws -> PhoneIdentity {
        let key = try signingKey()
        guard let publicKey = SecKeyCopyPublicKey(key) else { throw BenchError("Missing public key") }
        let info = try PhoneCertificate.publicInfo(publicKey)
        var stored = try find(info)
        if stored == nil {
            let bytes = try PhoneCertificate.issue(key)
            guard let cert = SecCertificateCreateWithData(nil, bytes as CFData) else {
                throw BenchError("Invalid device certificate")
            }
            let item: [CFString: Any] = [kSecClass: kSecClassCertificate, kSecValueRef: cert,
                                         kSecAttrAccessible: kSecAttrAccessibleWhenUnlockedThisDeviceOnly]
            try check(SecItemAdd(item as CFDictionary, nil), "Store public certificate")
            stored = try find(info)
        }
        guard let (identity, bytes) = stored else { throw BenchError("Keychain could not pair the certificate and key") }
        let url = URL.documentsDirectory.appendingPathComponent("iphone.cer")
        try bytes.write(to: url, options: .atomic)
        let fingerprint = SHA256.hash(data: info).map { String(format: "%02x", $0) }.joined()
        return PhoneIdentity(identity: identity, fingerprint: fingerprint, publicFile: url)
    }
}
