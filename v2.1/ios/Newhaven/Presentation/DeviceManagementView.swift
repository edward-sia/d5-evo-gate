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
                case .devices: devices
                case .device(let id):
                    if let current = model.roster.first(where: { $0.id == id }) {
                        detail(current)
                    } else if !model.busy {
                        Heading("Device no longer listed")
                        Button("Back to devices") { path.removeLast() }.buttonStyle(GateButton(.link))
                    }
                case .legacy: legacy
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

    private var devices: some View {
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
            refresh
        }
    }

    private var refresh: some View {
        Button("Refresh", systemImage: "arrow.clockwise") { model.refreshDevices() }
            .buttonStyle(GateButton(.link)).disabled(model.busy)
    }

    @ViewBuilder private func detail(_ device: Tenant) -> some View {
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
        if model.pending != nil && !model.busy { refresh }
        Spacer()
        Button("Delete device", systemImage: "trash", role: .destructive) { removal = device }
            .buttonStyle(GateButton(.danger)).disabled(!model.canManage)
    }

    @ViewBuilder private var legacy: some View {
        Heading("Legacy access", "Shared access for older apps.")
        if model.legacyAvailable {
            Button(model.grace ? "Turn off" : "Turn on", systemImage: "clock.arrow.circlepath") {
                guard let revision = model.revision else { return }
                if model.grace { model.setLegacy(false, expected: revision) }
                else { enableLegacyRevision = revision }
            }.buttonStyle(GateButton(.secondary)).disabled(!model.canManage)
        } else if !model.busy { Text("Legacy access is unavailable.") }
        if model.pending != nil && !model.busy { refresh }
    }
}
