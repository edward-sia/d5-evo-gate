import PhotosUI
import SwiftUI
import UniformTypeIdentifiers
import VisionKit

struct RequestPicker: View {
    @EnvironmentObject private var model: AccessModel
    @State private var photo: PhotosPickerItem?
    @State private var choosingPhoto = false
    @State private var importing = false
    @State private var scanning = false
    @State private var decoding = false
    @State private var selection: UUID?

    var body: some View {
        VStack(alignment: .leading, spacing: 15) {
            Heading("Add device")
            if DataScannerViewController.isSupported {
                Button("Scan QR code", systemImage: "qrcode.viewfinder") { selection = model.beginImport(); scanning = selection != nil }
                    .buttonStyle(GateButton())
            }
            Menu {
                Button("Photos", systemImage: "photo") { selection = model.beginImport(); choosingPhoto = selection != nil }
                Button("Files", systemImage: "folder") { selection = model.beginImport(); importing = selection != nil }
            } label: {
                Label("Import request image", systemImage: "photo")
            }.buttonStyle(GateButton(.secondary))
            if decoding { ProgressView("Reading request…") }
        }
        .disabled(!model.canManage || decoding)
        .opacity(model.isOwner ? 1 : 0).frame(height: model.isOwner ? nil : 0).accessibilityHidden(!model.isOwner)
        .photosPicker(isPresented: $choosingPhoto, selection: $photo, matching: .images)
        .onChange(of: photo) { _, item in
            guard let item else { return }
            photo = nil
            importImage {
                try await RequestFiles.readPhoto(item)
            }
        }
        .fileImporter(isPresented: $importing, allowedContentTypes: [.image]) { result in
            if case .failure(let error) = result {
                if let selection, (error as? CocoaError)?.code != .userCancelled { model.finishImport(selection, .failure(error)) }
                return
            }
            importImage {
                try RequestFiles.readFile(result.get())
            }
        }
        .sheet(isPresented: $scanning) {
            NavigationStack {
                RequestScanner { result in
                    scanning = false
                    guard let selection, let gate = model.trust?.id else { return }
                    model.finishImport(selection, Result { try JoinRequest(text: result.get(), gate: gate) })
                }
                .navigationTitle("Scan request")
                .toolbar { Button("Cancel") { scanning = false } }
            }
        }
    }

    private func importImage(_ load: @escaping () async throws -> Data) {
        guard let selection, let gate = model.trust?.id else { return }
        decoding = true
        Task { @MainActor in
            defer { decoding = false }
            do {
                let data = try await load()
                let request = try await Task.detached { try RequestImage.decode(data, gate: gate) }.value
                model.finishImport(selection, .success(request))
            } catch { model.finishImport(selection, .failure(error)) }
        }
    }
}
