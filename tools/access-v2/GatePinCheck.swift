// Exercise CryptoKit's P-256 import/export on the same public fixtures as Java.
import CryptoKit
import Foundation

enum FixtureError: Error {
    case invalidBase64, expectedKeyMismatch, unexpectedKeyMatch
}

let directory = URL(fileURLWithPath: CommandLine.arguments[1], isDirectory: true)
func readFixture(_ name: String) throws -> String {
    try String(contentsOf: directory.appendingPathComponent(name), encoding: .utf8)
        .trimmingCharacters(in: .whitespacesAndNewlines)
}

func fingerprint(_ name: String) throws -> String {
    guard let der = Data(base64Encoded: try readFixture(name)) else { throw FixtureError.invalidBase64 }
    let key = try P256.Signing.PublicKey(derRepresentation: der)
    return SHA256.hash(data: key.derRepresentation).map { String(format: "%02x", $0) }.joined()
}

let expected = try readFixture("gate-pin.hex")
guard try fingerprint("gate-public.spki.b64") == expected else { throw FixtureError.expectedKeyMismatch }
guard try fingerprint("other-public.spki.b64") != expected else { throw FixtureError.unexpectedKeyMatch }
print("CryptoKit: expected gate key matched and other key rejected")
