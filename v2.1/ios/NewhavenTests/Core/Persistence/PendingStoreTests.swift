import CryptoKit
import Security
import XCTest

@testable import NewhavenV2

final class PendingStoreTests: AccessTests {
    func testInterruptedOperationPersistsAndBlocksOverwrite() throws {
        let key = UUID().uuidString
        let store = PendingStore(scope: key)
        defer { try? store.clear() }
        XCTAssertNil(try store.load())
        try store.begin(.movement)
        XCTAssertEqual(try PendingStore(scope: key).load(), .movement)
        XCTAssertThrowsError(try store.begin(.revoke(gate)))
        XCTAssertEqual(try store.load(), .movement)
        try store.clear()
        XCTAssertNil(try store.load())
    }

    #if targetEnvironment(simulator)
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
    #endif
}
