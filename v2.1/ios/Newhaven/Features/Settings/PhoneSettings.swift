import SwiftUI

struct PhoneSettings: View {
    @EnvironmentObject private var model: AccessModel
    let request: JoinRequest
    let showCode: () -> Void
    let showAdvanced: () -> Void

    var body: some View {
        Heading("This phone", model.roleLabel)
        RequestID(value: request.shortID)
        VStack(spacing: 0) {
            GateRow(title: "Check access", icon: "arrow.clockwise", navigates: false) {
                model.checkAccess()
            }.disabled(model.busy)
            GateRow(title: "Request code", icon: "qrcode") { showCode() }
            GateRow(title: "Advanced", icon: "slider.horizontal.3") { showAdvanced() }
        }
        if let last = model.lastConfirmed {
            Text("Last confirmed · \(last)").font(.footnote).foregroundStyle(Color.muted)
        }
    }
}
