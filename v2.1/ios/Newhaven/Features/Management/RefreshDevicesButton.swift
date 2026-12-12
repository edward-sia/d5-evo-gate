import SwiftUI

struct RefreshDevicesButton: View {
    @EnvironmentObject private var model: AccessModel

    var body: some View {
        Button("Refresh", systemImage: "arrow.clockwise") { model.refreshDevices() }
            .buttonStyle(GateButton(.link)).disabled(model.busy)
    }
}
