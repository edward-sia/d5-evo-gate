import SwiftUI

struct LegacyAccess: View {
    @EnvironmentObject private var model: AccessModel
    let confirmEnable: (UInt32) -> Void

    var body: some View {
        Heading("Legacy access", "Shared access for older apps.")
        if model.legacyAvailable {
            Button(model.grace ? "Turn off" : "Turn on", systemImage: "clock.arrow.circlepath") {
                guard let revision = model.revision else { return }
                if model.grace { model.setLegacy(false, expected: revision) }
                else { confirmEnable(revision) }
            }.buttonStyle(GateButton(.secondary)).disabled(!model.canManage)
        } else if !model.busy { Text("Legacy access is unavailable.") }
        if model.pending != nil && !model.busy { RefreshDevicesButton() }
    }
}
