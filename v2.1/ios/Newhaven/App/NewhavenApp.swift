import SwiftUI

@main struct NewhavenApp: App {
    @StateObject private var model = AccessModel()
    @Environment(\.scenePhase) private var phase

    var body: some Scene {
        WindowGroup {
            NewhavenView()
                .environmentObject(model)
                .onAppear { model.prepare() }
        }
        .onChange(of: phase) { _, next in model.sceneChanged(next) }
    }
}
