import SwiftUI

struct DeviceList: View {
    @EnvironmentObject private var model: AccessModel
    @Binding var path: [GatePage]

    var body: some View {
        Group {
            Heading("Devices", model.revision == nil ? "" : "\(model.roster.count) of \(Tenant.capacity) tenants")
            Button("Add device", systemImage: "plus") { path.append(.add) }
                .buttonStyle(GateButton()).disabled(!model.canManage)
            if model.draft != nil { Text("Open Add device to finish reviewing the request.").font(.footnote) }
            VStack(spacing: 0) {
                ForEach(model.roster) { device in
                    GateRow(title: device.label, icon: "iphone", detail: device.unit.isEmpty ? "" : "Unit \(device.unit)",
                            value: device.state, positive: device.enabled) { path.append(.device(device.id)) }
                }
            }
            RefreshDevicesButton()
        }
    }
}
