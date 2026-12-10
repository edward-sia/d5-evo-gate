import SwiftUI
import Foundation

@main struct GateBench: App {
    var body: some Scene { WindowGroup { BenchView() } }
}

final class BenchModel: ObservableObject {
    @Published private(set) var phone: PhoneIdentity?
    @Published private(set) var running = false
    @Published private(set) var status = "Preparing the Secure Enclave key…"
    private var link: BluetoothLink?
    private var session: GateTLS?
    private var timeout: Timer?
    private var started = ProcessInfo.processInfo.systemUptime
    private var authenticatedMs: Int?
    private var frameLimit = 20

    func prepare() {
        guard phone == nil else { return }
        do {
            phone = try PhoneIdentity.load()
            status = "Add this public certificate to the bench build before testing."
        } catch { status = error.localizedDescription }
    }

    private func resource(_ name: String) throws -> Data {
        guard let url = Bundle.main.url(forResource: name, withExtension: "der") else {
            throw BenchError("Missing public bench configuration")
        }
        return try Data(contentsOf: url)
    }

    func start(small: Bool, wrongPin: Bool) {
        guard let phone, !running else { return }
        started = ProcessInfo.processInfo.systemUptime
        authenticatedMs = nil
        running = true
        status = "Looking for D5-Bench…"
        do {
            let session = try GateTLS(identity: phone.identity, serverName: "bench-gate", root: resource("root"),
                                      pinnedLeaf: resource(wrongPin ? "root" : "gate"))
            self.session = session
            let link = BluetoothLink(limit: small ? 20 : 244)
            self.link = link
            link.onError = { [weak self] in self?.finish($0) }
            link.onLimit = { [weak self] limit in
                self?.frameLimit = limit
                self?.status = "Authenticating with \(limit)-byte frames…"
            }
            link.onReceive = { [weak session] bytes in session?.receive(bytes) }
            session.onCiphertext = { [weak link] bytes in link?.enqueue(bytes) }
            session.onError = { [weak self] message in self?.finish(message) }
            session.onAuthenticated = { [weak self, weak session] in
                guard let self else { return }
                self.authenticatedMs = self.elapsedMs
                session?.send(Data([0x50]))
            }
            session.onPlaintext = { [weak self] bytes in
                guard let self, let authenticatedMs = self.authenticatedMs else { return }
                guard bytes == Data([0x41]) else { return self.finish("Invalid acknowledgement") }
                self.finish("Authenticated in \(authenticatedMs) ms. Acknowledged in \(self.elapsedMs) ms total (\(self.frameLimit)-byte frames).")
            }
            try session.start()
            link.start()
            timeout = Timer.scheduledTimer(withTimeInterval: 95, repeats: false) { [weak self] _ in
                self?.finish("Timed out waiting for the bench.")
            }
        } catch { finish(error.localizedDescription) }
    }

    private var elapsedMs: Int {
        Int((ProcessInfo.processInfo.systemUptime - started) * 1000)
    }

    func finish(_ message: String) {
        guard running else { return }
        timeout?.invalidate()
        timeout = nil
        link?.stop()
        link = nil
        session?.stop()
        session = nil
        running = false
        status = message
    }
}

struct BenchView: View {
    @Environment(\.scenePhase) private var phase
    @StateObject private var model = BenchModel()
    @State private var small = false
    @State private var wrongPin = false

    #if targetEnvironment(simulator)
    private let keyLabel = "Simulator public key · SHA-256"
    #else
    private let keyLabel = "Secure Enclave public key · SHA-256"
    #endif

    var body: some View {
        NavigationStack {
            Form {
                Section {
                    Text("Send one encrypted test message to the detached ESP32.")
                }
                if let phone = model.phone {
                    Section(keyLabel) {
                        Text(phone.fingerprint).font(.system(.footnote, design: .monospaced)).textSelection(.enabled)
                        ShareLink(item: phone.publicFile) {
                            Label("Share public certificate", systemImage: "square.and.arrow.up")
                        }.disabled(model.running)
                    }
                    Section("Test options") {
                        Toggle("Limit frames to 20 bytes", isOn: $small)
                        Toggle("Use a wrong gate pin (expect rejection)", isOn: $wrongPin)
                    }.disabled(model.running)
                    Button(model.running ? "Cancel" : "Test authentication") {
                        if model.running { model.finish("Test cancelled.") }
                        else { model.start(small: small, wrongPin: wrongPin) }
                    }
                }
                Section("Status") { Text(model.status) }
            }
            .navigationTitle("Gate Bench")
        }
        .onAppear { model.prepare() }
        .onChange(of: phase) { _, next in
            if next == .background { model.finish("Test cancelled in background.") }
            if next == .active { model.prepare() }
        }
    }
}
