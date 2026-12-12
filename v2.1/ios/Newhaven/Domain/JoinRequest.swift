import Foundation
import Security

struct JoinRequest: Equatable, Identifiable {
    let gate: Data
    let certificate: Data
    let id: Data
    var shortID: String { id.shortID }

    init(gate: Data, certificate: Data) throws {
        guard gate.count == 32, (1...768).contains(certificate.count),
              let cert = SecCertificateCreateWithData(nil, certificate as CFData),
              let issuer = SecCertificateCopyNormalizedIssuerSequence(cert),
              let subject = SecCertificateCopyNormalizedSubjectSequence(cert),
              issuer as Data == subject as Data else {
            throw AccessError("The request has an invalid phone certificate.")
        }
        self.gate = gate
        self.certificate = certificate
        id = try GateTrust.id(for: certificate)
    }

    var text: String {
        "D5V2." + (gate + certificate).base64EncodedString()
            .replacingOccurrences(of: "+", with: "-")
            .replacingOccurrences(of: "/", with: "_")
            .replacingOccurrences(of: "=", with: "")
    }

    init(text: String, gate: Data) throws {
        let malformed = AccessError("This image does not contain a valid Newhaven request.")
        guard text.hasPrefix("D5V2."), text.utf8.count <= 1072 else { throw malformed }
        let raw = text.dropFirst(5).replacingOccurrences(of: "-", with: "+").replacingOccurrences(of: "_", with: "/")
        let padding = String(repeating: "=", count: (4 - raw.utf8.count % 4) % 4)
        guard let bytes = Data(base64Encoded: raw + padding), bytes.count > 32 else { throw malformed }
        guard bytes.prefix(32) == gate else { throw AccessError("This request is for a different gate.") }
        try self.init(gate: gate, certificate: Data(bytes.dropFirst(32)))
        guard self.text == text else { throw malformed }
    }
}
