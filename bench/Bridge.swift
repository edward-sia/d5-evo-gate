import Foundation

@main struct Bridge {
    static func main() {
        let cap = ProcessInfo.processInfo.environment["D5_BENCH_FRAME_BYTES"] ?? "244"
        let link = BluetoothLink(limit: Int(cap) ?? 0)
        link.onError = { message in
            FileHandle.standardError.write(Data((message + "\n").utf8))
            exit(1)
        }
        link.onLimit = { FileHandle.standardError.write(Data("Bench frame limit \($0) bytes\n".utf8)) }
        link.onReceive = { FileHandle.standardOutput.write($0) }
        FileHandle.standardInput.readabilityHandler = { handle in
            let bytes = handle.availableData
            if bytes.isEmpty { exit(0) }
            DispatchQueue.main.async { link.enqueue(bytes) }
        }
        link.start()
        withExtendedLifetime(link) { RunLoop.main.run() }
    }
}
