import SwiftUI

struct PhoneSettings: View {
    @EnvironmentObject private var model: AccessModel
    let path: [GatePage]
    let request: JoinRequest
    let go: ([GatePage]) -> Void
    let openManagement: (GatePage) -> Void
    @Binding var replace: Bool
    let export: (JoinRequest, Bool) -> Void

    private var roleLabel: String {
        switch model.lastRole {
        case .owner: "Admin"
        case .tenant: "Tenant"
        case .disabled: "Disabled"
        case .some(.none): "New phone"
        case nil: "Unchecked"
        }
    }

    var body: some View {
        switch path.last {
        case .settings:
            Heading("Settings")
            VStack(spacing: 0) {
                if model.isOwner {
                    GateRow(title: "Devices", icon: "iphone") { openManagement(.devices) }.disabled(model.busy)
                }
                GateRow(title: "This phone", icon: "touchid", value: roleLabel) { go(path + [.phone]) }
                if model.isOwner && model.legacyAvailable {
                    GateRow(title: "Legacy access", icon: "clock.arrow.circlepath", value: model.grace ? "On" : "Off") {
                        openManagement(.legacy)
                    }.disabled(model.busy)
                }
            }
            Spacer()
            Text("Newhaven \(Bundle.main.infoDictionary?["CFBundleShortVersionString"] as? String ?? "")")
                .font(.subheadline).foregroundStyle(Color.muted).frame(maxWidth: .infinity)
        case .phone:
            Heading("This phone", roleLabel)
            RequestID(value: request.shortID)
            VStack(spacing: 0) {
                GateRow(title: "Check access", icon: "arrow.clockwise", navigates: false) {
                    model.checkAccess()
                }.disabled(model.busy)
                GateRow(title: "Request code", icon: "qrcode") { go(path + [.code]) }
                GateRow(title: "Advanced", icon: "slider.horizontal.3") { go(path + [.advanced]) }
            }
            if let last = model.lastConfirmed {
                Text("Last confirmed · \(last)").font(.footnote).foregroundStyle(Color.muted)
            }
        case .advanced:
            Heading("Advanced")
            VStack(spacing: 0) {
                if model.showsSetup {
                    GateRow(title: "Admin setup & recovery", icon: "key") { go(path + [.setup]) }
                        .disabled(model.busy)
                }
                if model.canReplaceKey {
                    GateRow(title: "Replace phone key", icon: "arrow.triangle.2.circlepath") { replace = true }
                }
            }
        case .setup:
            if model.showsSetup {
                Heading("Admin setup & recovery", "Export this phone’s public certificate for USB setup or Admin replacement.")
                Text("Phone fingerprint · SHA-256").font(.subheadline).foregroundStyle(Color.muted)
                Text(request.id.hex).font(.footnote.monospaced()).textSelection(.enabled)
                Button("Export public certificate", systemImage: "square.and.arrow.up") { export(request, false) }
                    .buttonStyle(GateButton(.secondary)).disabled(model.busy)
                Text("After USB setup, use Check access near the gate.").font(.subheadline).foregroundStyle(Color.muted)
            }
        case .code:
            Heading("Request code")
            if let image = try? RequestImage.render(request, caption: false) {
                Image(uiImage: image).interpolation(.none).resizable().scaledToFit().frame(maxWidth: 350)
                    .clipShape(RoundedRectangle(cornerRadius: 16)).frame(maxWidth: .infinity)
                    .accessibilityLabel("Newhaven device request QR code")
            } else { Text("Cannot display the request code.") }
            RequestID(value: request.shortID)
            Button("Share request", systemImage: "square.and.arrow.up") { export(request, true) }
                .buttonStyle(GateButton()).disabled(model.busy)
        default: EmptyView()
        }
    }
}
