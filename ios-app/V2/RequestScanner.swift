import SwiftUI
import VisionKit
import AVFoundation

struct RequestScanner: UIViewControllerRepresentable {
    let complete: (Result<String, Error>) -> Void

    final class Coordinator: NSObject, DataScannerViewControllerDelegate {
        private var completion: ((Result<String, Error>) -> Void)?
        init(_ completion: @escaping (Result<String, Error>) -> Void) { self.completion = completion }

        func finish(_ result: Result<String, Error>) {
            let callback = completion
            completion = nil
            callback?(result)
        }

        func dataScanner(_ scanner: DataScannerViewController, didAdd addedItems: [RecognizedItem],
                         allItems: [RecognizedItem]) {
            guard allItems.count == 1, case .barcode(let barcode) = allItems[0],
                  let text = barcode.payloadStringValue else { return }
            scanner.stopScanning()
            finish(.success(text))
        }

        func dataScanner(_ scanner: DataScannerViewController,
                         becameUnavailableWithError error: DataScannerViewController.ScanningUnavailable) {
            finish(.failure(AccessError("Camera scanning is unavailable. Import a saved image instead.")))
        }
    }

    func makeCoordinator() -> Coordinator { Coordinator(complete) }

    func makeUIViewController(context: Context) -> DataScannerViewController {
        let scanner = DataScannerViewController(recognizedDataTypes: [.barcode(symbologies: [.qr])],
                                                qualityLevel: .accurate, recognizesMultipleItems: true,
                                                isGuidanceEnabled: true, isHighlightingEnabled: true)
        scanner.delegate = context.coordinator
        let coordinator = context.coordinator
        Task { @MainActor [weak scanner] in
            guard await AVCaptureDevice.requestAccess(for: .video),
                  DataScannerViewController.isAvailable else {
                coordinator.finish(.failure(AccessError("Allow Camera in Settings or import a saved image.")))
                return
            }
            do { try scanner?.startScanning() }
            catch { coordinator.finish(.failure(error)) }
        }
        return scanner
    }

    func updateUIViewController(_ controller: DataScannerViewController, context: Context) {}
    static func dismantleUIViewController(_ controller: DataScannerViewController, coordinator: Coordinator) {
        controller.delegate = nil
        controller.stopScanning()
    }
}

struct SharedFile: Identifiable {
    let url: URL
    var id: URL { url }
}

struct ShareSheet: UIViewControllerRepresentable {
    let file: URL
    func makeUIViewController(context: Context) -> UIActivityViewController {
        UIActivityViewController(activityItems: [file], applicationActivities: nil)
    }
    func updateUIViewController(_ controller: UIActivityViewController, context: Context) {}
}
