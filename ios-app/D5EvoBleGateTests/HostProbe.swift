// macOS-only integration runner. Every exchange starts a new controller
// process so authorization has to survive reopening the registry.
import Foundation
import Security

@main struct HostProbe {
    static func main() {
        do { try run() }
        catch { FileHandle.standardError.write(Data((error.localizedDescription + "\n").utf8)); exit(1) }
    }

    static func read(_ path: String) throws -> Data { try Data(contentsOf: URL(fileURLWithPath: path)) }

    static func identity(_ name: String) throws -> SecIdentity {
        let options: [String: Any] = [kSecImportExportPassphrase as String: "fixture",
                                       kSecImportToMemoryOnly as String: true]
        var items: CFArray?
        try check(SecPKCS12Import(try read(name + ".p12") as CFData, options as CFDictionary, &items), "Open synthetic identity")
        guard let entry = (items as? [[String: Any]])?.first,
              let value = entry[kSecImportItemIdentity as String] else { throw AccessError("Missing synthetic identity") }
        return value as! SecIdentity
    }

    static func exchange(_ action: AccessAction, as name: String, gate: GateTrust,
                         provision: Bool = false, expectDenial: Bool = false,
                         requireMatchedRejection: Bool = false, expectedResult: AccessResult = .ok) throws -> Receipt? {
        let request = AccessRequest(action, gate: gate.id)
        let frame = try request.frame()
        let tls = try GateTLS(identity: identity(name), serverName: gate.name, root: gate.root,
                              pinnedLeaf: gate.leaf)
        let server = Process()
        server.executableURL = URL(fileURLWithPath: "./controller")
        if provision { server.arguments = ["owner.cer"] }
        let input = Pipe(), output = Pipe(), errors = Pipe()
        server.standardInput = input
        server.standardOutput = output
        server.standardError = errors
        var result: Result<Receipt, Error>?
        var buffer = ReplyBuffer()
        tls.onError = { if result == nil { result = .failure(AccessError($0)) } }
        tls.onCiphertext = { bytes in
            do { try input.fileHandleForWriting.write(contentsOf: bytes) }
            catch { result = .failure(error) }
        }
        tls.onAuthenticated = { tls.send(frame) }
        tls.onPlaintext = { bytes in
            do {
                if let receipt = try buffer.append(bytes, for: request) { result = .success(receipt) }
            } catch { result = .failure(error) }
        }
        try server.run()
        defer {
            tls.stop()
            output.fileHandleForReading.readabilityHandler = nil
            input.fileHandleForWriting.closeFile()
            if server.isRunning { server.terminate() }
        }
        output.fileHandleForReading.readabilityHandler = { handle in
            let bytes = handle.availableData
            if bytes.isEmpty { handle.readabilityHandler = nil }
            DispatchQueue.main.async {
                if bytes.isEmpty { tls.disconnected() }
                else {
                    for offset in stride(from: 0, to: bytes.count, by: 18) {
                        tls.receive(Data(bytes[offset..<min(offset + 18, bytes.count)]))
                    }
                }
            }
        }
        try tls.start()
        let deadline = Date().addingTimeInterval(10)
        while result == nil && Date() < deadline {
            RunLoop.main.run(until: Date().addingTimeInterval(0.01))
        }
        guard let result else { throw AccessError("Timed out waiting for controller") }
        input.fileHandleForWriting.closeFile()
        while server.isRunning && Date() < deadline {
            RunLoop.main.run(until: Date().addingTimeInterval(0.01))
        }
        guard !server.isRunning else { throw AccessError("Controller did not close") }
        let diagnostics = String(decoding: errors.fileHandleForReading.readDataToEndOfFile(), as: UTF8.self)
        if requireMatchedRejection {
            guard case .failure = result, server.terminationStatus == 1,
                  diagnostics.contains("Exact client certificate matched"),
                  diagnostics.contains("Handshake rejected") else {
                throw AccessError("Expected an exact phone certificate followed by handshake rejection")
            }
            return nil
        }
        if expectDenial {
            if case .success(let receipt) = result {
                guard [.denied, .revoked].contains(receipt.result) else {
                    throw AccessError("Revoked credential was not denied")
                }
            } else {
                guard server.terminationStatus == 1,
                      diagnostics.contains("Handshake rejected") || diagnostics.contains("Wrong bench client")
                else { throw AccessError("Controller did not confirm rejection") }
            }
            return nil
        }
        let receipt = try result.get()
        guard server.terminationStatus == 0, receipt.result == expectedResult else {
            throw AccessError("Controller failed operation \(action.code), result \(receipt.result.rawValue)")
        }
        return receipt
    }

    static func run() throws {
        signal(SIGPIPE, SIG_IGN)
        let base = ".gate-local/v2/public/"
        func text(_ name: String) throws -> String {
            String(decoding: try read(base + name), as: UTF8.self).trimmingCharacters(in: .whitespacesAndNewlines)
        }
        let trust = try GateTrust(root: read(base + "root.der"), leaf: read(base + "gate.der"),
                                  name: text("server-name.txt"), pin: text("pin.hex"))
        func imported() throws -> JoinRequest {
            try JoinRequest(text: String(decoding: read("request.txt"), as: UTF8.self), gate: trust.id)
        }
        func roster() throws -> Receipt {
            guard let reply = try exchange(.list(cursor: 0, revision: 0), as: "owner", gate: trust),
                  reply.role == .owner, reply.next == nil else { throw AccessError("Missing roster") }
            return reply
        }
        let step = CommandLine.arguments[1]
        switch step {
        case "expiredPhoneRejected":
            _ = try exchange(.status, as: "tenant", gate: trust, requireMatchedRejection: true)
        case "expiredPhoneAccepted":
            guard try exchange(.status, as: "tenant", gate: trust)?.role == .tenant else {
                throw AccessError("Expected the enrolled tenant on the clockless host model")
            }
        case "share":
            let request = try JoinRequest(gate: trust.id, certificate: read("tenant.cer"))
            try request.text.write(toFile: "request.txt", atomically: true, encoding: .utf8)
        case "grant":
            let fresh = !FileManager.default.fileExists(atPath: "state")
            guard let owner = try exchange(.status, as: "owner", gate: trust, provision: fresh), owner.role == .owner else {
                throw AccessError("Local owner proof failed")
            }
            let request = try imported()
            _ = try exchange(.grant(request, "Alice", "2B", owner.revision), as: "owner", gate: trust)
            let list = try roster()
            guard list.revision == owner.revision + 1,
                  list.devices == [Tenant(id: request.id, label: "Alice", unit: "2B",
                                           enabled: true, generation: list.revision)] else {
                throw AccessError("Grant readback failed")
            }
        case "ped":
            guard let status = try exchange(.status, as: "tenant", gate: trust), status.role == .tenant,
                  let movement = try exchange(.pedestrian(status.pedToken), as: "tenant", gate: trust),
                  movement.role == .tenant else { throw AccessError("Tenant pedestrian request failed") }
        case "legacyOn", "legacyOff":
            let enabled = step == "legacyOn"
            let before = try roster()
            guard before.legacyAvailable else { throw AccessError("Owner switch unavailable") }
            _ = try exchange(.setLegacy(enabled, before.revision), as: "owner", gate: trust)
            let after = try roster()
            guard after.legacyAvailable, after.grace == enabled, after.devices == before.devices,
                  after.revision == before.revision + (before.grace == enabled ? 0 : 1) else {
                throw AccessError("Legacy access readback failed")
            }
        case "legacyDenied":
            guard let status = try exchange(.status, as: "tenant", gate: trust),
                  status.role == .tenant, !status.legacyAvailable,
                  let denied = try exchange(.setLegacy(!status.grace, status.revision), as: "tenant",
                                            gate: trust, expectedResult: .denied),
                  !denied.legacyAvailable else { throw AccessError("Expected tenant denial") }
            let after = try roster()
            guard after.revision == status.revision, after.grace == status.grace else {
                throw AccessError("Tenant attempt changed legacy access")
            }
        case "disable", "enable":
            let enabled = step == "enable"
            let id = try imported().id
            let before = try roster()
            _ = try exchange(.setEnabled(id, enabled, before.revision), as: "owner", gate: trust)
            let after = try roster()
            guard after.revision == before.revision + 1, after.devices.count == 1,
                  let row = after.devices.first, row.id == id, row.enabled == enabled,
                  row.generation == after.revision else { throw AccessError("State readback failed") }
        case "disabled":
            guard let status = try exchange(.status, as: "tenant", gate: trust),
                  status.role == .disabled, status.pedToken == 0 else { throw AccessError("Expected disabled") }
        case "revoke":
            let list = try roster()
            _ = try exchange(.delete(imported().id, list.revision), as: "owner", gate: trust)
            guard try roster().devices.isEmpty else { throw AccessError("Delete readback failed") }
        case "deny":
            _ = try exchange(.status, as: "tenant", gate: trust, expectDenial: true)
        default: throw AccessError("Unknown step")
        }
    }
}
