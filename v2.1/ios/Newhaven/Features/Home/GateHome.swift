import SwiftUI

struct GateHome: View {
    @EnvironmentObject private var model: AccessModel
    let showCode: () -> Void

    var body: some View {
        if model.lastRole != .disabled {
            Rectangle().fill(.clear).aspectRatio(model.offersRequest ? 400.0 / 208 : 400.0 / 242, contentMode: .fit)
                .overlay { Image("NewhavenGate").resizable().scaledToFill() }
                .clipShape(RoundedRectangle(cornerRadius: 16)).accessibilityHidden(true)
        }
        if model.role.canMove {
            Spacer(minLength: 6)
            if model.pending != .movement || model.sendingMovement {
                TimelineView(.periodic(from: .now, by: 1)) { _ in
                    let seconds = model.cooldownSeconds
                    if model.canRequestMovement {
                        Label("Ready", systemImage: "checkmark.circle")
                            .font(.callout.weight(.semibold)).foregroundStyle(Color.good).frame(maxWidth: .infinity)
                    }
                    Button(model.sendingMovement ? "Sending…" : seconds > 0 ? "Wait \(seconds)s" : "Pedestrian",
                           systemImage: "figure.walk") { model.pedestrian() }
                        .buttonStyle(GateButton(.large)).disabled(!model.canRequestMovement)
                    Text(seconds > 0 ? "Request accepted" : " ")
                        .font(.subheadline).foregroundStyle(Color.muted).frame(maxWidth: .infinity)
                }
            }
        } else {
            if model.offersRequest {
                Heading("Join Newhaven", "Show or send your code to the Admin.")
                Button("Request code", systemImage: "qrcode", action: showCode).buttonStyle(GateButton())
            } else if model.lastRole == .disabled {
                Heading("Access disabled", "Ask your Admin to restore access.")
            } else { Spacer(minLength: 6) }
            Button("Check access", systemImage: "arrow.clockwise") { model.checkAccess() }
                .buttonStyle(GateButton(model.offersRequest ? .link : .primary)).disabled(model.busy)
            if model.message.isEmpty || model.checkedRole != nil {
                Text(model.lastConfirmed.map { "Last confirmed · \($0)" } ?? "Access not checked")
                    .font(.subheadline).foregroundStyle(Color.muted).frame(maxWidth: .infinity)
            }
        }
    }
}
