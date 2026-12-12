import Foundation

struct JoinRequest: Equatable, Identifiable {
    let gate: Data
    let certificate: Data
    let id: Data
    var shortID: String { id.shortID }
}
