import Foundation
import Security

// Exercise the iPhone certificate encoder with an ephemeral software fixture.
@main struct IssueFixture {
    static func main() throws {
        let bytes = FileHandle.standardInput.readDataToEndOfFile()
        let options: [CFString: Any] = [
            kSecAttrKeyType: kSecAttrKeyTypeECSECPrimeRandom, kSecAttrKeyClass: kSecAttrKeyClassPrivate,
            kSecAttrKeySizeInBits: 256
        ]
        guard let key = SecKeyCreateWithData(bytes as CFData, options as CFDictionary, nil) else {
            throw BenchError("Invalid synthetic key")
        }
        FileHandle.standardOutput.write(try PhoneCertificate.issue(key))
    }
}
