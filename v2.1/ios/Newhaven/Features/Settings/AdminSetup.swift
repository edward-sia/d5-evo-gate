import SwiftUI

struct AdminSetup: View {
    @EnvironmentObject private var model: AccessModel
    let request: JoinRequest
    let export: () -> Void

    var body: some View {
        if model.showsSetup {
            Heading("Admin setup & recovery", "Export this phone’s public certificate for USB setup or Admin replacement.")
            Text("Phone fingerprint · SHA-256").font(.subheadline).foregroundStyle(Color.muted)
            Text(request.id.hex).font(.footnote.monospaced()).textSelection(.enabled)
            Button("Export public certificate", systemImage: "square.and.arrow.up") { export() }
                .buttonStyle(GateButton(.secondary)).disabled(model.busy)
            Text("After USB setup, use Check access near the gate.").font(.subheadline).foregroundStyle(Color.muted)
        }
    }
}
