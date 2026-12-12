import CryptoKit
import Foundation
import Security

struct GateTrust {
    let root: Data
    let leaf: Data
    let name: String
    let id: Data

    static func id(for certificate: Data) throws -> Data {
        guard let cert = SecCertificateCreateWithData(nil, certificate as CFData),
              SecCertificateCopyData(cert) as Data == certificate,
              let key = SecCertificateCopyKey(cert),
              let attributes = SecKeyCopyAttributes(key) as? [CFString: Any],
              attributes[kSecAttrKeyType] as? String == kSecAttrKeyTypeECSECPrimeRandom as String,
              attributes[kSecAttrKeySizeInBits] as? Int == 256
        else { throw AccessError("A valid P-256 certificate is required.") }
        return Data(SHA256.hash(data: try PhoneCertificate.publicInfo(key)))
    }

    init(root: Data, leaf: Data, name: String, pin: String) throws {
        id = try Self.id(for: leaf)
        guard SecCertificateCreateWithData(nil, root as CFData) != nil,
              pin == id.hex, !name.isEmpty, name.utf8.count <= 253,
              name.range(of: #"^[a-zA-Z0-9.-]+$"#, options: .regularExpression) != nil else {
            throw AccessError("This build has invalid gate settings. Ask the owner for the correct app.")
        }
        self.root = root
        self.leaf = leaf
        self.name = name
    }

    static func load() throws -> Self {
        func file(_ name: String) throws -> Data {
            guard let url = Bundle.main.url(forResource: name, withExtension: nil) else {
                throw AccessError("Missing gate configuration. Ask the owner for the correct app.")
            }
            return try Data(contentsOf: url)
        }
        func text(_ name: String) throws -> String {
            String(decoding: try file(name), as: UTF8.self).trimmingCharacters(in: .whitespacesAndNewlines)
        }
        return try Self(root: file("root.der"), leaf: file("gate.der"),
                        name: text("server-name.txt"), pin: text("pin.hex"))
    }
}
