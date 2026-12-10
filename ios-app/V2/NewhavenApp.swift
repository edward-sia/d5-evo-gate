import SwiftUI

@main struct NewhavenApp: App {
    @StateObject private var model = AccessModel()
    @Environment(\.scenePhase) private var phase

    var body: some Scene {
        WindowGroup {
            NewhavenView()
                .environmentObject(model)
                .onAppear { model.prepare() }
        }
        .onChange(of: phase) { _, next in model.sceneChanged(next) }
    }
}

extension Color {
    private static func pair(_ light: Int, _ dark: Int) -> Color {
        Color(uiColor: UIColor { traits in
            let rgb = traits.userInterfaceStyle == .dark ? dark : light
            return UIColor(red: CGFloat(rgb >> 16) / 255, green: CGFloat(rgb >> 8 & 255) / 255,
                           blue: CGFloat(rgb & 255) / 255, alpha: 1)
        })
    }

    static let paper = pair(0xffffff, 0x19232c)
    static let ink = pair(0x13283c, 0xf4f6fa)
    static let muted = pair(0x536475, 0xb3c0cc)
    static let soft = pair(0xeff3f6, 0x25323d)
    static let linkInk = pair(0x174e81, 0x98ceff)
    static let action = pair(0x123f68, 0xa3d2ff)
    static let actionText = pair(0xffffff, 0x102c46)
    static let good = pair(0x11684e, 0x7ddbb2)
    static let danger = pair(0xab3028, 0xffaaa0)
    static let caution = pair(0x784806, 0xffcf89)
    static let cautionFill = pair(0xfff3db, 0x43341e)
}

struct GateButton: ButtonStyle {
    enum Kind { case primary, large, secondary, link, danger }
    let kind: Kind
    @Environment(\.isEnabled) private var enabled

    init(_ kind: Kind = .primary) { self.kind = kind }

    func makeBody(configuration: Configuration) -> some View {
        let filled = kind == .primary || kind == .large
        configuration.label
            .font((kind == .large ? Font.title3 : .callout).weight(.semibold))
            .multilineTextAlignment(.center)
            .padding(.horizontal, 12).padding(.vertical, 10)
            .frame(maxWidth: .infinity, minHeight: kind == .large ? 76 : filled || kind == .secondary ? 54 : 44)
            .foregroundStyle(filled ? Color.actionText : kind == .danger ? .danger : .linkInk)
            .background(filled ? Color.action : kind == .secondary ? .soft : .clear,
                        in: RoundedRectangle(cornerRadius: 16))
            .contentShape(Rectangle())
            .opacity(enabled ? (configuration.isPressed ? 0.74 : 1) : 0.55)
    }
}

struct Heading: View {
    let title: String
    let detail: String
    init(_ title: String, _ detail: String = "") { self.title = title; self.detail = detail }
    var body: some View {
        VStack(alignment: .leading, spacing: 6) {
            Text(title).font(.title.weight(.semibold)).tracking(-0.7).accessibilityAddTraits(.isHeader)
            if !detail.isEmpty { Text(detail).font(.subheadline).foregroundStyle(Color.muted) }
        }
    }
}

struct GateRow: View {
    let title: String
    let icon: String
    var detail = ""
    var value = ""
    var positive = false
    var navigates = true
    let action: () -> Void

    var body: some View {
        Button(action: action) {
            HStack(spacing: 12) {
                Image(systemName: icon).frame(width: 22).accessibilityHidden(true)
                VStack(alignment: .leading, spacing: 3) {
                    Text(title).font(.callout.weight(.semibold))
                    if !detail.isEmpty { Text(detail).font(.subheadline).foregroundStyle(Color.muted) }
                }
                Spacer(minLength: 0)
                if !value.isEmpty { Text(value).font(.subheadline).foregroundStyle(positive ? Color.good : .muted) }
                if navigates { Image(systemName: "chevron.right").accessibilityHidden(true) }
            }
            .multilineTextAlignment(.leading)
            .padding(.vertical, 16).contentShape(Rectangle()).overlay(alignment: .bottom) { Color.muted.opacity(0.22).frame(height: 1) }
        }.buttonStyle(.plain)
    }
}

struct RequestID: View {
    let value: String
    var body: some View {
        VStack(alignment: .leading, spacing: 6) {
            Text("Request ID").font(.subheadline).foregroundStyle(Color.muted)
            Text(value).font(.body.monospaced().weight(.semibold)).tracking(1).textSelection(.enabled)
                .accessibilityLabel(value.map(String.init).joined(separator: " "))
        }
    }
}

enum GatePage: Hashable {
    case settings, phone, advanced, setup, code, devices, device(Data), add, legacy

    var backLabel: String {
        switch self {
        case .settings: "Settings"
        case .phone: "This phone"
        case .advanced: "Advanced"
        case .devices: "Devices"
        case .add: "Add device"
        default: "Back"
        }
    }
}

struct NewhavenView: View {
    @EnvironmentObject private var model: AccessModel
    @State private var path: [GatePage]
    @State private var share: SharedFile?
    @State private var replace = false

    init(path: [GatePage] = []) { _path = State(initialValue: path) }

    var body: some View {
        GeometryReader { size in
            ScrollView {
                VStack(alignment: .leading, spacing: 15) {
                    header.padding(.bottom, 7)
                    if path.count > 1 || path.last == .code {
                        Button(path.dropLast().last?.backLabel ?? "Gate", systemImage: "chevron.left") {
                            go(Array(path.dropLast()))
                        }
                            .font(.callout.weight(.semibold)).frame(minHeight: 44)
                    }
                    if model.grace {
                        warning((model.role == .none ? "Legacy was on at the last check." : "Legacy is on.") +
                                " Older apps can still use the shared phrase after individual access is removed.")
                    }
                    if !path.isEmpty { ConnectionStatus() }
                    if let request = model.phone?.request {
                        screen(request)
                    } else {
                        Heading("Device setup")
                        Button("Try again") { model.prepare() }.buttonStyle(GateButton())
                    }
                    if path.isEmpty { ConnectionStatus() }
                }
                .padding(.horizontal, 21).padding(.top, 22).padding(.bottom, 23)
                .frame(maxWidth: 520, minHeight: size.size.height, alignment: .topLeading)
                .frame(maxWidth: .infinity)
            }
            .id(path)
            .scrollDismissesKeyboard(.interactively)
        }
        .background(Color.paper.ignoresSafeArea()).foregroundStyle(Color.ink).tint(Color.linkInk)
        .onChange(of: model.showsSetup) { _, allowed in
            if !allowed && path.last == .setup { go([.settings, .phone]) }
        }
        .onChange(of: model.checkedRole) { _, role in
            if role != nil && path.last == .phone { path = [] }
        }
        .sheet(item: $share) { ShareSheet(file: $0.url) }
        .alert("Replace phone key?", isPresented: $replace) {
            Button("Keep current key", role: .cancel) {}
            Button("Replace key", role: .destructive) {
                guard model.canReplaceKey else { return }
                go([])
                model.prepare(replace: true)
            }
        } message: {
            Text("If this is still the Admin phone, you will need USB recovery and your recovery code to regain Admin access. A new tenant key needs approval. Remove old grants separately.")
        }
    }

    private func go(_ next: [GatePage]) {
        if path.last == .add { model.cancelImport() }
        if !model.busy && model.pending == nil { model.message = "" }
        path = next
    }

    private var header: some View {
        HStack(spacing: 10) {
            Image("NewhavenMark").resizable().frame(width: 32, height: 32)
                .clipShape(RoundedRectangle(cornerRadius: 9)).accessibilityHidden(true)
            Text("Newhaven").font(.title3.weight(.semibold)).tracking(-0.6)
            Spacer()
            Button {
                go(path.isEmpty ? [.settings] : [])
            } label: {
                Image(systemName: path.isEmpty ? "gearshape" : "house")
                    .foregroundStyle(Color.ink).frame(width: 44, height: 44).background(Color.soft, in: Circle())
            }
            .accessibilityLabel(path.isEmpty ? "Settings" : "Back to gate")
            .disabled(model.phone == nil)
        }
    }

    private var roleLabel: String {
        switch model.lastRole {
        case .owner: "Admin"
        case .tenant: "Tenant"
        case .disabled: "Disabled"
        case .some(.none): "New phone"
        case nil: "Unchecked"
        }
    }

    @ViewBuilder private func screen(_ request: JoinRequest) -> some View {
        switch path.last {
        case nil:
            GateHome { go(path + [.code]) }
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
                Button("Export public certificate", systemImage: "square.and.arrow.up") { export(request, image: false) }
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
            Button("Share request", systemImage: "square.and.arrow.up") { export(request, image: true) }
                .buttonStyle(GateButton()).disabled(model.busy)
        case .devices, .add, .device, .legacy:
            DeviceManagementView(path: $path)
        }
    }

    private func openManagement(_ page: GatePage) {
        go(path + [page])
        model.refreshDevices()
    }

    private func export(_ request: JoinRequest, image: Bool) {
        do { share = SharedFile(url: try RequestImage.export(request, image: image)) }
        catch { model.message = error.localizedDescription }
    }
}

private struct GateHome: View {
    @EnvironmentObject private var model: AccessModel
    let showCode: () -> Void

    var body: some View {
        if model.lastRole != .disabled {
            Rectangle().fill(.clear).aspectRatio(model.offersRequest ? 400.0 / 208 : 400.0 / 242, contentMode: .fit)
                .overlay { Image("NewhavenGate").resizable().scaledToFill() }
                .clipShape(RoundedRectangle(cornerRadius: 16)).accessibilityHidden(true)
        }
        if model.role.canMove {
            Spacer(minLength: 6)
            if model.pending != .movement || model.sendingMovement {
                TimelineView(.periodic(from: .now, by: 1)) { _ in
                    let seconds = model.cooldownSeconds
                    if model.canRequestMovement {
                        Label("Ready", systemImage: "checkmark.circle")
                            .font(.callout.weight(.semibold)).foregroundStyle(Color.good).frame(maxWidth: .infinity)
                    }
                    Button(model.sendingMovement ? "Sending…" : seconds > 0 ? "Wait \(seconds)s" : "Pedestrian",
                           systemImage: "figure.walk") { model.pedestrian() }
                        .buttonStyle(GateButton(.large)).disabled(!model.canRequestMovement)
                    Text(seconds > 0 ? "Request accepted" : " ")
                        .font(.subheadline).foregroundStyle(Color.muted).frame(maxWidth: .infinity)
                }
            }
        } else {
            if model.offersRequest {
                Heading("Join Newhaven", "Show or send your code to the Admin.")
                Button("Request code", systemImage: "qrcode", action: showCode).buttonStyle(GateButton())
            } else if model.lastRole == .disabled {
                Heading("Access disabled", "Ask your Admin to restore access.")
            } else { Spacer(minLength: 6) }
            Button("Check access", systemImage: "arrow.clockwise") { model.checkAccess() }
                .buttonStyle(GateButton(model.offersRequest ? .link : .primary)).disabled(model.busy)
            if model.message.isEmpty || model.checkedRole != nil {
                Text(model.lastConfirmed.map { "Last confirmed · \($0)" } ?? "Access not checked")
                    .font(.subheadline).foregroundStyle(Color.muted).frame(maxWidth: .infinity)
            }
        }
    }
}

private func warning(_ text: String) -> some View {
    Text(text).font(.subheadline).foregroundStyle(Color.caution).padding(13)
        .frame(maxWidth: .infinity, alignment: .leading).background(Color.cautionFill, in: RoundedRectangle(cornerRadius: 12))
}

private struct ConnectionStatus: View {
    @EnvironmentObject var model: AccessModel
    @State private var abandon = false

    var body: some View {
        if !model.message.isEmpty && model.checkedRole == nil {
            HStack {
                if model.busy { ProgressView() }
                Text(model.message)
            }
            .font(.subheadline).foregroundStyle(Color.muted).frame(maxWidth: .infinity)
            .accessibilityElement(children: .combine)
        }
        if let pending = model.pending, !model.busy || (pending == .movement && !model.sendingMovement) {
            warning(pending.warning)
            if pending == .movement {
                Button("I checked the gate") { model.clearMovementWarning() }.buttonStyle(GateButton(.secondary)).disabled(model.busy)
            } else {
                Button("Dismiss reminder", role: .destructive) { abandon = true }
                    .buttonStyle(GateButton(.danger))
                    .alert("Dismiss unconfirmed change?", isPresented: $abandon) {
                        Button("Cancel", role: .cancel) {}
                        Button("Dismiss", role: .destructive) { model.abandonManagementReminder() }
                    } message: { Text("Outcome unknown. Check current settings.") }
            }
        }
        if model.busy { Button("Cancel", role: .cancel) { model.cancel() }.buttonStyle(GateButton(.link)) }
    }
}
