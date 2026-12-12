import SwiftUI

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

    @ViewBuilder private func screen(_ request: JoinRequest) -> some View {
        switch path.last {
        case nil:
            GateHome { go(path + [.code]) }
        case .settings:
            SettingsView(showPhone: { go(path + [.phone]) }, openManagement: openManagement)
        case .phone:
            PhoneSettings(request: request, showCode: { go(path + [.code]) },
                          showAdvanced: { go(path + [.advanced]) })
        case .advanced:
            AdvancedSettings(showSetup: { go(path + [.setup]) }, replace: $replace)
        case .setup:
            AdminSetup(request: request) { export(request, image: false) }
        case .code:
            RequestCode(request: request) { export(request, image: true) }
        case .devices, .add, .device, .legacy:
            DeviceManagementView(path: $path)
        }
    }

    private func openManagement(_ page: GatePage) {
        go(path + [page])
        model.refreshDevices()
    }

    private func export(_ request: JoinRequest, image: Bool) {
        do { share = SharedFile(url: try RequestFiles.export(request, image: image)) }
        catch { model.message = error.localizedDescription }
    }
}
