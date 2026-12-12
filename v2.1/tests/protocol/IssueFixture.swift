import Foundation
import Security

@main struct IssueFixture {
    static func main() throws {
        let bytes = FileHandle.standardInput.readDataToEndOfFile()
        let options: [CFString: Any] = [
            kSecAttrKeyType: kSecAttrKeyTypeECSECPrimeRandom, kSecAttrKeyClass: kSecAttrKeyClassPrivate,
            kSecAttrKeySizeInBits: 256
        ]
        guard let key = SecKeyCreateWithData(bytes as CFData, options as CFDictionary, nil) else {
            throw GateSecurityError("Invalid synthetic key")
        }
        FileHandle.standardOutput.write(try PhoneCertificate.issue(key, commonName: "D5 Bench iPhone"))
    }
}
