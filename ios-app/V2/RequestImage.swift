import CoreImage.CIFilterBuiltins
import ImageIO
import UIKit

enum RequestImage {
    static func render(_ request: JoinRequest, caption: Bool = true) throws -> UIImage {
        let qr = CIFilter.qrCodeGenerator()
        qr.message = Data(request.text.utf8)
        qr.correctionLevel = "M"
        guard let source = qr.outputImage,
              let code = CIContext().createCGImage(source, from: source.extent) else {
            throw AccessError("Cannot create the request image.")
        }
        let pixels = CGFloat(code.width * 8)
        let margin: CGFloat = 48
        let size = CGSize(width: pixels + 2 * margin, height: pixels + 2 * margin + (caption ? 96 : 0))
        let format = UIGraphicsImageRendererFormat()
        format.scale = 1
        format.opaque = true
        return UIGraphicsImageRenderer(size: size, format: format).image { context in
            UIColor.white.setFill()
            context.fill(CGRect(origin: .zero, size: size))
            context.cgContext.interpolationQuality = .none
            UIImage(cgImage: code).draw(in: CGRect(x: margin, y: margin, width: pixels, height: pixels))
            guard caption else { return }
            let style = NSMutableParagraphStyle()
            style.alignment = .center
            let caption = "Newhaven access request\nRequest ID  \(request.shortID)"
            caption.draw(in: CGRect(x: 0, y: pixels + 2 * margin, width: size.width, height: 96),
                         withAttributes: [.foregroundColor: UIColor.black, .paragraphStyle: style,
                                          .font: UIFont.systemFont(ofSize: 30, weight: .medium)])
        }
    }

    static func decode(_ data: Data, gate: Data) throws -> JoinRequest {
        guard data.count <= 12 * 1024 * 1024,
              let source = CGImageSourceCreateWithData(data as CFData, nil) else {
            throw AccessError("Choose an image up to 12 MB.")
        }
        let options: [CFString: Any] = [
            kCGImageSourceCreateThumbnailFromImageAlways: true,
            kCGImageSourceCreateThumbnailWithTransform: true,
            kCGImageSourceThumbnailMaxPixelSize: 2048
        ]
        guard let image = CGImageSourceCreateThumbnailAtIndex(source, 0, options as CFDictionary) else {
            throw AccessError("Unable to read the image.")
        }
        let detector = CIDetector(ofType: CIDetectorTypeQRCode, context: nil,
                                  options: [CIDetectorAccuracy: CIDetectorAccuracyHigh])
        guard let results = detector?.features(in: CIImage(cgImage: image)), results.count == 1,
              let text = (results[0] as? CIQRCodeFeature)?.messageString else {
            throw AccessError("Choose a clear image containing exactly one request code.")
        }
        return try JoinRequest(text: text, gate: gate)
    }

    static func export(_ request: JoinRequest, image: Bool) throws -> URL {
        let directory = FileManager.default.temporaryDirectory.appendingPathComponent("Newhaven-\(request.shortID)")
        try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
        let file = directory.appendingPathComponent(image ? "Newhaven-\(request.shortID).png" : "iphone.cer")
        if image {
            guard let png = try render(request).pngData() else { throw AccessError("Cannot export the request.") }
            try png.write(to: file, options: [.atomic, .completeFileProtection])
        } else {
            try request.certificate.write(to: file, options: [.atomic, .completeFileProtection])
        }
        return file
    }
}
