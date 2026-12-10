import Foundation
import Security

// macOS 15+ keeps the disposable host test identity entirely in memory.
@main struct AppleProbe {
    static func main() {
        do { try run() }
        catch { FileHandle.standardError.write(Data((error.localizedDescription + "\n").utf8)); exit(1) }
    }

    static func run() throws {
        func read(_ name: String) throws -> Data { try Data(contentsOf: URL(fileURLWithPath: name)) }
        var items: CFArray?
        let options = [kSecImportExportPassphrase as String: "fixture", kSecImportToMemoryOnly as String: true] as [String: Any]
        try check(SecPKCS12Import(try read(CommandLine.arguments[1]) as CFData, options as CFDictionary, &items), "Test identity")
        guard let entry = (items as? [[String: Any]])?.first,
              let value = entry[kSecImportItemIdentity as String] else { throw BenchError("Missing test identity") }
        let flags = Set(CommandLine.arguments.dropFirst(2))
        let tls = try GateTLS(identity: value as! SecIdentity,
                              serverName: flags.contains("--wrong-name") ? "different-gate" : "bench-gate",
                              root: read(flags.contains("--wrong-root") ? "apple.cer" : ".local/public/root.der"),
                              pinnedLeaf: read(flags.contains("--wrong-pin") ? ".local/public/root.der" : ".local/public/gate.der"))
        let server = Process()
        server.executableURL = URL(fileURLWithPath: ".local/host")
        let input = Pipe(), output = Pipe()
        server.standardInput = input
        server.standardOutput = output
        try server.run()
        var result: Result<Void, Error>?
        defer {
            tls.stop()
            output.fileHandleForReading.readabilityHandler = nil
            input.fileHandleForWriting.closeFile()
            if server.isRunning { server.terminate() }
        }
        tls.onError = { result = .failure(BenchError($0)) }
        tls.onCiphertext = { bytes in
            if flags.contains("--disconnect") { tls.disconnected() }
            else { input.fileHandleForWriting.write(bytes) }
        }
        tls.onAuthenticated = { tls.send(Data([0x50])) }
        tls.onPlaintext = { bytes in
            result = bytes == Data([0x41]) ? .success(()) : .failure(BenchError("Invalid acknowledgement"))
        }
        output.fileHandleForReading.readabilityHandler = { handle in
            let bytes = handle.availableData
            if bytes.isEmpty { handle.readabilityHandler = nil }
            DispatchQueue.main.async {
                if bytes.isEmpty { tls.disconnected() }
                else {
                    // Exercise the same delivery granularity as minimum-MTU BLE.
                    for offset in stride(from: 0, to: bytes.count, by: 18) {
                        tls.receive(Data(bytes[offset..<min(offset + 18, bytes.count)]))
                    }
                }
            }
        }
        try tls.start()
        let deadline = Date().addingTimeInterval(8)
        while result == nil && Date() < deadline {
            RunLoop.main.run(until: Date().addingTimeInterval(0.01))
        }
        guard let result else { throw BenchError("Apple TLS timed out") }
        try result.get()
        print("Apple TLS acknowledged")
    }
}
