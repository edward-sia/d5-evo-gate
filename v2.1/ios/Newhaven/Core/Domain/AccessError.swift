import Foundation

struct AccessError: LocalizedError {
    let message: String
    init(_ message: String) { self.message = message }
    var errorDescription: String? { message }
    static let invalid = AccessError("The gate sent an invalid or mismatched reply. Reconnect and check access.")
}
