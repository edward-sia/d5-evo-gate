import SwiftUI

extension AccessModel {
    var roleLabel: String {
        switch lastRole {
        case .owner: "Admin"
        case .tenant: "Tenant"
        case .disabled: "Disabled"
        case .some(.none): "New phone"
        case nil: "Unchecked"
        }
    }
}

struct SettingsView: View {
    @EnvironmentObject private var model: AccessModel
    let showPhone: () -> Void
    let openManagement: (GatePage) -> Void

    var body: some View {
        Heading("Settings")
        VStack(spacing: 0) {
            if model.isOwner {
                GateRow(title: "Devices", icon: "iphone") { openManagement(.devices) }.disabled(model.busy)
            }
            GateRow(title: "This phone", icon: "touchid", value: model.roleLabel) { showPhone() }
            if model.isOwner && model.legacyAvailable {
                GateRow(title: "Legacy access", icon: "clock.arrow.circlepath", value: model.grace ? "On" : "Off") {
                    openManagement(.legacy)
                }.disabled(model.busy)
            }
        }
        Spacer()
        Text("Newhaven \(Bundle.main.infoDictionary?["CFBundleShortVersionString"] as? String ?? "")")
            .font(.subheadline).foregroundStyle(Color.muted).frame(maxWidth: .infinity)
    }
}
