import SwiftUI

struct ReviewRequest: View {
    @EnvironmentObject private var model: AccessModel
    let request: JoinRequest
    @Binding var path: [GatePage]
    @State private var confirmed = false

    var body: some View {
        Heading("Review request")
        RequestID(value: request.shortID)
        if model.phone?.request.id == request.id {
            Text("This is the Admin phone.")
        } else if let existing = model.roster.first(where: { $0.id == request.id }) {
            Text("Already added.")
            Button("View device") {
                model.draft = nil
                path[path.count - 1] = .device(existing.id)
            }.buttonStyle(GateButton()).disabled(!model.canManage)
        } else if model.roster.count >= Tenant.capacity {
            Text("Limit reached. Remove a device first.")
        } else {
            VStack(alignment: .leading, spacing: 6) {
                Text("Device name").font(.subheadline.weight(.semibold))
                TextField("Device name", text: $model.draftLabel).textFieldStyle(.roundedBorder)
                Text("Unit (optional)").font(.subheadline.weight(.semibold)).padding(.top, 9)
                TextField("Unit (optional)", text: $model.draftUnit).textFieldStyle(.roundedBorder)
                Toggle("I confirmed the sender", isOn: $confirmed).padding(.vertical, 9)
            }.disabled(!model.canManage)
            Button("Grant access", systemImage: "checkmark") {
                guard confirmed else { return }
                model.grant(request, label: model.draftLabel, unit: model.draftUnit)
                if model.busy { path.removeLast() }
            }
            .buttonStyle(GateButton())
            .disabled(!confirmed || !model.canManage || model.draftLabel.trimmingCharacters(in: CharacterSet(charactersIn: " ")).isEmpty)
        }
        Button("Cancel") { model.draft = nil; path.removeLast() }
            .buttonStyle(GateButton(.link)).disabled(model.busy)
    }
}
