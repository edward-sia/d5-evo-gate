import SwiftUI

func warning(_ text: String) -> some View {
    Text(text).font(.subheadline).foregroundStyle(Color.caution).padding(13)
        .frame(maxWidth: .infinity, alignment: .leading).background(Color.cautionFill, in: RoundedRectangle(cornerRadius: 12))
}

struct ConnectionStatus: View {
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
