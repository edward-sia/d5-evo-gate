import SwiftUI

struct RequestCode: View {
    @EnvironmentObject private var model: AccessModel
    let request: JoinRequest
    let share: () -> Void

    var body: some View {
        Heading("Request code")
        if let image = try? RequestImage.render(request, caption: false) {
            Image(uiImage: image).interpolation(.none).resizable().scaledToFit().frame(maxWidth: 350)
                .clipShape(RoundedRectangle(cornerRadius: 16)).frame(maxWidth: .infinity)
                .accessibilityLabel("Newhaven device request QR code")
        } else { Text("Cannot display the request code.") }
        RequestID(value: request.shortID)
        Button("Share request", systemImage: "square.and.arrow.up") { share() }
            .buttonStyle(GateButton()).disabled(model.busy)
    }
}
