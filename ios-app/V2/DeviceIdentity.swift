import Foundation
import Security

struct DeviceIdentity {
    let signingIdentity: SecIdentity
    let request: JoinRequest

    // The active key tag is local to this gate and device. A replacement is
    // selected only after its certificate and signing handle can be reopened.
    private static func pointer(_ gate: Data) -> [CFString: Any] {
        [kSecClass: kSecClassGenericPassword, kSecAttrService: "com.newhaven.gate.v2",
         kSecAttrAccount: gate.hex, kSecAttrSynchronizable: false]
    }

    private static func activeTag(_ gate: Data) throws -> Data? {
        var query = pointer(gate)
        query[kSecReturnData] = true
        var result: CFTypeRef?
        let status = SecItemCopyMatching(query as CFDictionary, &result)
        if status == errSecItemNotFound { return nil }
        try check(status, "Find this phone’s key")
        guard let tag = result as? Data else { throw AccessError("Cannot read this phone’s key reference.") }
        return tag
    }

    private static func key(_ tag: Data) throws -> SecKey? {
        let query: [CFString: Any] = [
            kSecClass: kSecClassKey, kSecAttrApplicationTag: tag, kSecAttrKeyClass: kSecAttrKeyClassPrivate,
            kSecAttrKeyType: kSecAttrKeyTypeECSECPrimeRandom, kSecAttrTokenID: kSecAttrTokenIDSecureEnclave,
            kSecReturnRef: true
        ]
        var found: CFTypeRef?
        let status = SecItemCopyMatching(query as CFDictionary, &found)
        if status == errSecItemNotFound { return nil }
        try check(status, "Open the device key")
        return (found as! SecKey)
    }

    private static func generate(_ tag: Data) throws -> SecKey {
        guard let protection = SecAccessControlCreateWithFlags(nil, kSecAttrAccessibleWhenUnlockedThisDeviceOnly,
                                                                 .privateKeyUsage, nil) else {
            throw AccessError("Unlock this iPhone to create a device key.")
        }
        let options: [CFString: Any] = [
            kSecAttrKeyType: kSecAttrKeyTypeECSECPrimeRandom, kSecAttrKeySizeInBits: 256,
            kSecAttrTokenID: kSecAttrTokenIDSecureEnclave,
            kSecPrivateKeyAttrs: [kSecAttrIsPermanent: true, kSecAttrApplicationTag: tag,
                                  kSecAttrAccessControl: protection] as [CFString: Any]
        ]
        guard let key = SecKeyCreateRandomKey(options as CFDictionary, nil) else {
            throw AccessError("Secure Enclave is unavailable. Unlock this iPhone and try again.")
        }
        let der = try PhoneCertificate.issue(key, commonName: "Newhaven iPhone")
        guard let cert = SecCertificateCreateWithData(nil, der as CFData) else {
            throw AccessError("Unable to create a public certificate.")
        }
        let item: [CFString: Any] = [kSecClass: kSecClassCertificate, kSecValueRef: cert,
                                      kSecAttrAccessible: kSecAttrAccessibleWhenUnlockedThisDeviceOnly]
        try check(SecItemAdd(item as CFDictionary, nil), "Save the public certificate")
        return key
    }

    private static func load(gate: Data, key: SecKey) throws -> Self {
        guard let publicKey = SecKeyCopyPublicKey(key) else { throw AccessError("Missing public key.") }
        let info = try PhoneCertificate.publicInfo(publicKey)
        let query: [CFString: Any] = [kSecClass: kSecClassIdentity, kSecReturnRef: true,
                                      kSecMatchLimit: kSecMatchLimitAll]
        var found: CFTypeRef?
        try check(SecItemCopyMatching(query as CFDictionary, &found), "Open the signing identity")
        for identity in found as? [SecIdentity] ?? [] {
            var cert: SecCertificate?
            try check(SecIdentityCopyCertificate(identity, &cert), "Read the public certificate")
            guard let cert, let candidate = SecCertificateCopyKey(cert),
                  (try? PhoneCertificate.publicInfo(candidate)) == info else { continue }
            let request = try JoinRequest(gate: gate, certificate: SecCertificateCopyData(cert) as Data)
            return DeviceIdentity(signingIdentity: identity, request: request)
        }
        throw AccessError("The key has no matching certificate. Use local owner recovery or request a new key.")
    }

    static func open(gate: Data, replace: Bool = false) throws -> Self {
        let previous = try activeTag(gate)
        if !replace, let previous, let existing = try key(previous) {
            return try load(gate: gate, key: existing)
        }
        let tag = Data("com.newhaven.gate.v2.\(UUID().uuidString)".utf8)
        let identity = try load(gate: gate, key: generate(tag))
        var item = pointer(gate)
        if previous == nil {
            item[kSecValueData] = tag
            item[kSecAttrAccessible] = kSecAttrAccessibleWhenUnlockedThisDeviceOnly
            try check(SecItemAdd(item as CFDictionary, nil), "Select the device key")
        } else {
            try check(SecItemUpdate(item as CFDictionary, [kSecValueData: tag] as CFDictionary),
                      "Select the replacement key")
        }
        return identity
    }
}
