import Foundation
import Security

// Simulator processes start in a different directory from the host runner.
let fixtures = URL(fileURLWithPath: CommandLine.arguments[0]).deletingLastPathComponent()
func cert(_ name: String) throws -> SecCertificate {
    let bytes = try Data(contentsOf: fixtures.appendingPathComponent(name + ".der"))
    guard let certificate = SecCertificateCreateWithData(nil, bytes as CFData)
    else { throw BenchError("Invalid test certificate") }
    return certificate
}

let pin = try GateTLS.keyBytes(cert("original"))
for line in try String(contentsOf: fixtures.appendingPathComponent("cases"), encoding: .utf8).split(separator: "\n") {
    let fields = line.split(separator: " ").map(String.init)
    let root = try cert(fields[0])
    let peer = try cert(fields[1])
    var result: SecTrust?
    try check(SecTrustCreateWithCertificates(peer, SecPolicyCreateBasicX509(), &result), "Fixture trust")
    guard let trust = result else { throw BenchError("Missing trust") }
    if fields[2] != "now" {
        guard let date = ISO8601DateFormatter().date(from: fields[2])
        else { throw BenchError("Invalid test date") }
        try check(SecTrustSetVerifyDate(trust, date as CFDate), "Fixture date")
    }
    do {
        try GateTLS.verifyGate(trust, root: root, serverName: "gate.local", expectedKey: pin)
        print("accept")
    } catch let error as BenchError where error.message == "Wrong gate pin" {
        print("identity")
    } catch let error as BenchError where error.message == "Gate certificate validation failed" {
        var cause: CFError?
        guard !SecTrustEvaluateWithError(trust, &cause), let cause else { throw error }
        switch OSStatus(CFErrorGetCode(cause)) {
        case errSecCertificateExpired, errSecCertificateNotValidYet: print("time")
        case errSecHostNameMismatch: print("identity")
        case errSecCreateChainFailed: print("chain")
        default:
            FileHandle.standardError.write(Data("Unexpected SecTrust error \(cause)\n".utf8))
            exit(1)
        }
    }
}
