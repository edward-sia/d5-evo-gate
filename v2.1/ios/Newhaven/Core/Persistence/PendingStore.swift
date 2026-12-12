import Foundation
import Security

struct PendingStore {
    let scope: String
    private var query: [CFString: Any] {
        [kSecClass: kSecClassGenericPassword, kSecAttrService: "com.newhaven.gate.v2.pending",
         kSecAttrAccount: scope, kSecAttrSynchronizable: false]
    }

    func load() throws -> PendingAction? {
        var lookup = query
        lookup[kSecReturnData] = true
        var result: CFTypeRef?
        let status = SecItemCopyMatching(lookup as CFDictionary, &result)
        if status == errSecItemNotFound { return nil }
        try check(status, "Read pending operation")
        guard let data = result as? Data else { throw AccessError("Unable to read pending operation.") }
        return try JSONDecoder().decode(PendingAction.self, from: data)
    }

    func begin(_ action: PendingAction) throws {
        var item = query
        item[kSecAttrAccessible] = kSecAttrAccessibleWhenUnlockedThisDeviceOnly
        item[kSecValueData] = try JSONEncoder().encode(action)
        try check(SecItemAdd(item as CFDictionary, nil), "Save pending operation")
    }

    func clear() throws {
        let status = SecItemDelete(query as CFDictionary)
        if status != errSecItemNotFound { try check(status, "Clear pending operation") }
    }
}
