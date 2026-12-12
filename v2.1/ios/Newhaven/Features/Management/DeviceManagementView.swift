import SwiftUI

struct DeviceManagementView: View {
    @EnvironmentObject private var model: AccessModel
    @Binding var path: [GatePage]
    @State private var removal: Tenant?
    @State private var enableLegacyRevision: UInt32?

    var body: some View {
        VStack(alignment: .leading, spacing: 15) {
            if path.last == .add && model.draft == nil { RequestPicker() }
            if case .device(let id) = path.last, let previous = model.unconfirmedDevice,
               previous.id == id, !model.roster.contains(where: { $0.id == id }), model.pending != nil {
                Heading(previous.label, previous.unit.isEmpty ? "" : "Unit \(previous.unit)")
                Toggle("Pedestrian access", isOn: .constant(previous.enabled)).disabled(true)
                Text("Last confirmed · \(previous.state)").font(.subheadline).foregroundStyle(Color.muted)
                RequestID(value: id.shortID)
                Button("Refresh", systemImage: "arrow.clockwise") { model.checkAccess(includeDevices: true) }
                    .buttonStyle(GateButton(.secondary)).disabled(model.busy)
            } else if !model.isOwner {
                Heading("Check Admin access", model.draft == nil
                        ? "Check access near the gate to manage devices."
                        : "Request imported. Check access to review it as Admin.")
                Button("Check access", systemImage: "arrow.clockwise") { model.checkAccess(includeDevices: true) }
                    .buttonStyle(GateButton()).disabled(model.busy)
            } else {
                switch path.last {
                case .devices: DeviceList(path: $path)
                case .device(let id):
                    if let current = model.roster.first(where: { $0.id == id }) {
                        DeviceDetail(device: current) { removal = current }
                    } else if !model.busy {
                        Heading("Device no longer listed")
                        Button("Back to devices") { path.removeLast() }.buttonStyle(GateButton(.link))
                    }
                case .legacy: LegacyAccess { enableLegacyRevision = $0 }
                case .add:
                    if let request = model.draft {
                        ReviewRequest(request: request, path: $path).id(request.id)
                    }
                default: EmptyView()
                }
            }
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topLeading)
        .onChange(of: model.isOwner) { _, owner in
            if !owner { removal = nil; enableLegacyRevision = nil }
        }
        .onChange(of: model.revision) { _, revision in
            guard revision != nil, model.pending == nil else { return }
            if case let .device(id) = path.last, !model.roster.contains(where: { $0.id == id }) {
                path.removeLast()
            }
        }
        .alert("Allow shared access?", isPresented: Binding(
            get: { enableLegacyRevision != nil },
            set: { if !$0 { enableLegacyRevision = nil } }
        ), presenting: enableLegacyRevision) { revision in
            Button("Cancel", role: .cancel) {}
            Button("Turn on Legacy access", role: .destructive) { model.setLegacy(true, expected: revision) }
        } message: { _ in
            Text("Older apps can still use the shared phrase after you disable or delete a phone.")
        }
        .alert("Delete device?", isPresented: Binding(get: { removal != nil },
                                                      set: { if !$0 { removal = nil } }),
               presenting: removal) { device in
            Button("Cancel", role: .cancel) {}
            Button("Delete", role: .destructive) { model.delete(device) }
        } message: { device in
            Text("\(device.displayName)\nRequest ID \(device.id.shortID)\nThis phone will need approval again." +
                 (model.grace ? "\nOlder apps may retain shared access." : ""))
        }
    }
}
