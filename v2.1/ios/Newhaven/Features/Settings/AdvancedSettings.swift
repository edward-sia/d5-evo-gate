import SwiftUI

struct AdvancedSettings: View {
    @EnvironmentObject private var model: AccessModel
    let showSetup: () -> Void
    @Binding var replace: Bool

    var body: some View {
        Heading("Advanced")
        VStack(spacing: 0) {
            if model.showsSetup {
                GateRow(title: "Admin setup & recovery", icon: "key") { showSetup() }
                    .disabled(model.busy)
            }
            if model.canReplaceKey {
                GateRow(title: "Replace phone key", icon: "arrow.triangle.2.circlepath") { replace = true }
            }
        }
    }
}
