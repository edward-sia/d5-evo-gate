import CryptoKit
import Foundation
import Security

enum CertificateKey {
    static func id(for certificate: Data) throws -> Data {
        guard let cert = SecCertificateCreateWithData(nil, certificate as CFData),
              SecCertificateCopyData(cert) as Data == certificate,
              let key = SecCertificateCopyKey(cert),
              let attributes = SecKeyCopyAttributes(key) as? [CFString: Any],
              attributes[kSecAttrKeyType] as? String == kSecAttrKeyTypeECSECPrimeRandom as String,
              attributes[kSecAttrKeySizeInBits] as? Int == 256
        else { throw AccessError("A valid P-256 certificate is required.") }
        return Data(SHA256.hash(data: try publicInfo(key)))
    }

    static func publicInfo(_ key: SecKey) throws -> Data {
        guard let point = SecKeyCopyExternalRepresentation(key, nil) as Data?,
              point.count == 65, point.first == 4 else { throw GateSecurityError("Expected a P-256 key") }
        let algorithm = Data([0x30,0x13,0x06,0x07,0x2a,0x86,0x48,0xce,0x3d,0x02,0x01,
                              0x06,0x08,0x2a,0x86,0x48,0xce,0x3d,0x03,0x01,0x07])
        return DER.field(0x30, algorithm + DER.field(3, Data([0]) + point))
    }
}

enum DER {
    static func field(_ tag: UInt8, _ bytes: Data) -> Data {
        precondition(bytes.count <= 65535)
        let size = bytes.count
        let length: [UInt8]
        if size < 128 { length = [UInt8(size)] }
        else if size < 256 { length = [0x81, UInt8(size)] }
        else { length = [0x82, UInt8(size >> 8), UInt8(truncatingIfNeeded: size)] }
        return Data([tag] + length) + bytes
    }
}
