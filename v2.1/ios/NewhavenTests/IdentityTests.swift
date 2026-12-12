import XCTest
import CryptoKit
import Security

@testable import NewhavenV2

final class IdentityTests: AccessTests {
    func testWrongPinAndMissingPinPreventUse() throws {
        let cert = try certificate()
        let pin = try GateTrust.id(for: cert).hex
        _ = try GateTrust(root: cert, leaf: cert, name: "gate.local", pin: pin)
        for invalid in ["", String(repeating: "0", count: 64)] {
            XCTAssertThrowsError(try GateTrust(root: cert, leaf: cert, name: "gate.local", pin: invalid))
        }
    }

    func testIdentityPersistsForThisGateAndSigns() throws {
        let scope = Data(SHA256.hash(data: Data(UUID().uuidString.utf8)))
        let first = try DeviceIdentity.open(gate: scope)
        let again = try DeviceIdentity.open(gate: scope)
        XCTAssertEqual(first.request.id, again.request.id)
        var privateKey: SecKey?
        XCTAssertEqual(SecIdentityCopyPrivateKey(first.signingIdentity, &privateKey), errSecSuccess)
        let key = try XCTUnwrap(privateKey)
        let message = Data("Newhaven signing test".utf8)
        let signature = try XCTUnwrap(SecKeyCreateSignature(key, .ecdsaSignatureMessageX962SHA256, message as CFData, nil))
        let publicKey = try XCTUnwrap(SecKeyCopyPublicKey(key))
        XCTAssertTrue(SecKeyVerifySignature(publicKey, .ecdsaSignatureMessageX962SHA256, message as CFData, signature, nil))
        #if !targetEnvironment(simulator)
        XCTAssertNil(SecKeyCopyExternalRepresentation(key, nil))
        #endif
        let replacement = try DeviceIdentity.open(gate: scope, replace: true)
        XCTAssertNotEqual(replacement.request.id, first.request.id)
        XCTAssertEqual(try DeviceIdentity.open(gate: scope).request.id, replacement.request.id)
    }
}

#if targetEnvironment(simulator)
extension IdentityTests {
    func testMissingSelectedKeyRetainsTheGateScopeAndSelectsAReplacement() throws {
        let scope = Data(SHA256.hash(data: Data(UUID().uuidString.utf8)))
        let old = Data("com.newhaven.gate.v2.\(UUID().uuidString)".utf8)
        let pointer: [CFString: Any] = [
            kSecClass: kSecClassGenericPassword, kSecAttrService: "com.newhaven.gate.v2",
            kSecAttrAccount: scope.hex, kSecAttrSynchronizable: false
        ]
        var item = pointer
        item[kSecValueData] = old
        item[kSecAttrAccessible] = kSecAttrAccessibleWhenUnlockedThisDeviceOnly
        XCTAssertEqual(SecItemAdd(item as CFDictionary, nil), errSecSuccess)
        let selected = try DeviceIdentity.open(gate: scope)
        var lookup = pointer
        lookup[kSecReturnData] = true
        var result: CFTypeRef?
        XCTAssertEqual(SecItemCopyMatching(lookup as CFDictionary, &result), errSecSuccess)
        let tag = try XCTUnwrap(result as? Data)
        XCTAssertNotEqual(tag, old)
        XCTAssertTrue(tag.starts(with: "com.newhaven.gate.v2.".utf8))
        XCTAssertEqual(try DeviceIdentity.open(gate: scope).request, selected.request)
    }

    func testPriorJournalBlocksWritesUntilExplicitlyCleared() throws {
        let account = "v2.\(gate.hex).\(Data(SHA256.hash(data: Data(UUID().uuidString.utf8))).hex)"
        let journal = PendingStore(scope: account)
        let item: [CFString: Any] = [
            kSecClass: kSecClassGenericPassword, kSecAttrService: "com.newhaven.gate.v2.pending",
            kSecAttrAccount: account, kSecAttrSynchronizable: false,
            kSecAttrAccessible: kSecAttrAccessibleWhenUnlockedThisDeviceOnly,
            kSecValueData: Data(#"{"legacy":{"_0":false,"_1":8}}"#.utf8)
        ]
        XCTAssertEqual(SecItemAdd(item as CFDictionary, nil), errSecSuccess)
        defer { try? journal.clear() }
        XCTAssertEqual(try journal.load(), .legacy(false, 8))
        XCTAssertThrowsError(try journal.begin(.movement))
        XCTAssertEqual(try journal.load(), .legacy(false, 8))
    }
}
#endif
