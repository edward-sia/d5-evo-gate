import PhotosUI
import SwiftUI

enum RequestFiles {
    static func readPhoto(_ item: PhotosPickerItem) async throws -> Data {
        guard let data = try await item.loadTransferable(type: Data.self) else {
            throw AccessError("Could not open the selected photo.")
        }
        return data
    }

    static func readFile(_ url: URL) throws -> Data {
        let scoped = url.startAccessingSecurityScopedResource()
        defer { if scoped { url.stopAccessingSecurityScopedResource() } }
        let file = try FileHandle(forReadingFrom: url)
        defer { try? file.close() }
        return try file.read(upToCount: 12 * 1024 * 1024 + 1) ?? Data()
    }

    static func export(_ request: JoinRequest, image: Bool) throws -> URL {
        let directory = FileManager.default.temporaryDirectory.appendingPathComponent("Newhaven-\(request.shortID)")
        try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
        let file = directory.appendingPathComponent(image ? "Newhaven-\(request.shortID).png" : "iphone.cer")
        if image {
            guard let png = try RequestImage.render(request).pngData() else { throw AccessError("Cannot export the request.") }
            try png.write(to: file, options: [.atomic, .completeFileProtection])
        } else {
            try request.certificate.write(to: file, options: [.atomic, .completeFileProtection])
        }
        return file
    }
}
