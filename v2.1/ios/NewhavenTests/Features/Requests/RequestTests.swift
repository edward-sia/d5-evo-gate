import XCTest
import UIKit

@testable import NewhavenV2

final class RequestTests: AccessTests {
    func testValidationOrderDistinguishesImageGateAndCertificateErrors() throws {
        let malformed = "This image does not contain a valid Newhaven request."
        let invalid = "The request has an invalid phone certificate."
        let otherGate = Data(repeating: 0x43, count: 32)
        let invalidPhone = "D5V2." + (gate + Data([0])).base64EncodedString()
        let valid = try JoinRequest(gate: gate, certificate: certificate())
        for (text, expectedGate, error) in [
            ("D5V1." + valid.text.dropFirst(5), gate, malformed),
            ("D5V2." + String(repeating: "A", count: 1068), otherGate, malformed),
            (invalidPhone, otherGate, "This request is for a different gate."),
            (invalidPhone, gate, invalid),
            (valid.text + "=", gate, malformed)
        ] {
            XCTAssertThrowsError(try JoinRequest(text: text, gate: expectedGate)) {
                XCTAssertEqual($0.localizedDescription, error)
            }
        }
        XCTAssertThrowsError(try JoinRequest(gate: gate.dropLast(), certificate: valid.certificate)) {
            XCTAssertEqual($0.localizedDescription, invalid)
        }
        XCTAssertThrowsError(try CertificateKey.id(for: Data())) {
            XCTAssertEqual($0.localizedDescription, "A valid P-256 certificate is required.")
        }
    }

    func testJoinRequestRoundTripAndGateBinding() throws {
        let request = try JoinRequest(gate: gate, certificate: certificate())
        XCTAssertTrue(request.text.hasPrefix("D5V2."))
        XCTAssertFalse(request.text.contains("="))
        XCTAssertEqual(request.shortID.count, 12)
        XCTAssertEqual(try JoinRequest(text: request.text, gate: gate), request)
        XCTAssertThrowsError(try JoinRequest(text: request.text, gate: Data(repeating: 0, count: 32)))
        XCTAssertThrowsError(try JoinRequest(text: request.text + "=", gate: gate))
        XCTAssertThrowsError(try JoinRequest(text: String(request.text.dropLast(4)), gate: gate))
        XCTAssertThrowsError(try JoinRequest(gate: gate, certificate: Data(repeating: 0, count: 769)))
    }

    func testRequestImageRoundTripAfterJPEGSharing() throws {
        let join = try JoinRequest(gate: gate, certificate: certificate())
        let image = try RequestImage.render(join)
        let display = try RequestImage.render(join, caption: false)
        XCTAssertEqual(display.size.width, display.size.height)
        XCTAssertEqual(try RequestImage.decode(XCTUnwrap(display.pngData()), gate: gate), join)
        let compressed = try XCTUnwrap(image.jpegData(compressionQuality: 0.72))
        XCTAssertEqual(try RequestImage.decode(compressed, gate: gate), join)
        XCTAssertThrowsError(try RequestImage.decode(Data("invalid".utf8), gate: gate))
    }
}
