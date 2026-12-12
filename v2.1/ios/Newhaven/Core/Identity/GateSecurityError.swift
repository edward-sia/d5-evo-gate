import Foundation
import Security

struct GateSecurityError: LocalizedError {
    let message: String
    init(_ message: String) { self.message = message }
    var errorDescription: String? { message }
}

func check(_ status: OSStatus, _ operation: String) throws {
    guard status == errSecSuccess else { throw GateSecurityError("\(operation) failed (\(status))") }
}
