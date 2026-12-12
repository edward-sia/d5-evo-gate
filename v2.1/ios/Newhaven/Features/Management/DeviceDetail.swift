import SwiftUI

struct DeviceDetail: View {
    @EnvironmentObject private var model: AccessModel
    let device: Tenant
    let remove: () -> Void

    var body: some View {
        Heading(device.label, device.unit.isEmpty ? "" : "Unit \(device.unit)")
        Divider()
        Toggle(isOn: Binding(
            get: { device.enabled },
            set: { model.setEnabled($0, for: device) }
        )) {
            VStack(alignment: .leading, spacing: 4) {
                Text("Pedestrian access").font(.callout.weight(.semibold))
                Text(model.busy ? "Updating…" : model.pending == nil ? device.state : "Last confirmed · \(device.state)")
                    .font(.subheadline).foregroundStyle(Color.muted)
            }
        }
        .id(model.busy)
        .tint(Color(uiColor: UIColor(red: 0.08, green: 0.46, blue: 0.31, alpha: 1)))
        .disabled(!model.canManage)
        Divider()
        RequestID(value: device.id.shortID)
        if model.pending != nil && !model.busy { RefreshDevicesButton() }
        Spacer()
        Button("Delete device", systemImage: "trash", role: .destructive) { remove() }
            .buttonStyle(GateButton(.danger)).disabled(!model.canManage)
    }
}
