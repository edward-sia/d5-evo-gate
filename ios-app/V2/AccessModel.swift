import Foundation
import SwiftUI
import Security
import CoreBluetooth

// Keep the old grant/revoke cases decodable after an in-place upgrade.
// They lack revision evidence and always require explicit reconciliation.
enum PendingAction: Codable, Equatable {
    enum Change: String, Codable { case grant, enable, disable, delete }

    case movement
    case grant(Data)
    case revoke(Data)
    case change(Data, Change, UInt32)
    case legacy(Bool, UInt32)

    init?(_ action: AccessAction) {
        switch action {
        case .pedestrian: self = .movement
        case .grant(let request, _, _, let revision): self = .change(request.id, .grant, revision)
        case .delete(let id, let revision): self = .change(id, .delete, revision)
        case .setLegacy(let enabled, let revision): self = .legacy(enabled, revision)
        case .setEnabled(let id, let enabled, let revision):
            self = .change(id, enabled ? .enable : .disable, revision)
        default: return nil
        }
    }

    var warning: String {
        switch self {
        case .movement: return "Pedestrian request unconfirmed. Check the gate before making another request."
        case .grant(let id), .revoke(let id): return "Earlier change unconfirmed · \(id.shortID)"
        case .legacy: return "Legacy access unconfirmed · Older apps may still work"
        case .change(let id, let operation, _):
            return "\(operation.rawValue.capitalized) unconfirmed · \(id.shortID)"
        }
    }

    func readback(_ devices: [Tenant], revision: UInt32, legacy: Bool? = nil) -> String? {
        if case let .legacy(desired, expected) = self {
            guard legacy == desired, revision == expected || (expected < .max && revision == expected + 1)
            else { return nil }
            return desired ? "Legacy access on" : "Legacy access off"
        }
        guard case let .change(id, operation, expected) = self,
              expected < .max, revision == expected + 1 else { return nil }
        let device = devices.first { $0.id == id }
        if operation == .delete { return device == nil ? "Device absent" : nil }
        guard let device, device.generation == revision,
              device.enabled == (operation != .disable) else { return nil }
        return device.state
    }
}

// Write before transmission so termination during a write leaves a visible
// reminder even on the next launch. A read failure blocks new commands.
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

struct DevicePages {
    private(set) var devices = [Tenant]()
    private(set) var revision: UInt32?
    private var seen = Set<Data>()
    private var grace: Bool?
    private var legacyAvailable: Bool?

    mutating func append(_ page: Receipt) throws {
        guard page.result == .ok, page.role == .owner,
              revision == nil || revision == page.revision,
              grace == nil || grace == page.grace,
              legacyAvailable == nil || legacyAvailable == page.legacyAvailable,
              devices.count + page.devices.count <= Tenant.capacity else { throw AccessError.invalid }
        for device in page.devices {
            guard seen.insert(device.id).inserted else { throw AccessError.invalid }
            devices.append(device)
        }
        revision = page.revision
        grace = page.grace
        legacyAvailable = page.legacyAvailable
    }
}

final class AccessModel: ObservableObject {
    @Published private(set) var phone: DeviceIdentity?
    @Published private(set) var trust: GateTrust?
    @Published private(set) var role: AccessRole = .none
    // A navigation hint only. Nil means unchecked, AccessRole.none means a confirmed denial.
    @Published private(set) var lastRole: AccessRole?
    @Published private(set) var lastConfirmed: String?
    @Published private(set) var grace = false
    @Published private(set) var legacyAvailable = false
    @Published private(set) var roster: [Tenant] = []
    @Published private(set) var revision: UInt32?
    @Published private(set) var busy = false
    @Published private(set) var pending: PendingAction?
    // Presentation only. Never feed a stale row back into a mutation.
    @Published private(set) var unconfirmedDevice: Tenant?
    @Published private(set) var sendingMovement = false
    @Published private(set) var checkedRole: AccessRole?
    @Published var message = "" {
        didSet { checkedRole = nil }
    }
    private var currentImport: UUID?
    @Published var draft: JoinRequest? {
        didSet {
            if oldValue?.id != draft?.id { draftLabel = ""; draftUnit = "" }
        }
    }
    @Published var draftLabel = ""
    @Published var draftUnit = ""
    private var pedToken: UInt64 = 0
    private var pages = DevicePages()
    private let permission: BluetoothPermission
    private var waitingForPermission = false
    private var active = true
    private let makeExchange: () -> AccessExchange
    private var client: AccessExchange?
    private var scope: String?
    private let defaults = UserDefaults.standard
    private var includeDevices = false
    private let now: () -> Date
    private var cooldownUntil = Date.distantPast

    convenience init(permission: BluetoothPermission = PhoneBluetoothPermission(),
                     makeExchange: @escaping () -> AccessExchange = { AccessClient() }) {
        self.init(permission: permission, now: Date.init, makeExchange: makeExchange)
    }

    init(permission: BluetoothPermission, now: @escaping () -> Date, makeExchange: @escaping () -> AccessExchange) {
        self.now = now
        self.permission = permission
        self.makeExchange = makeExchange
    }

    var isOwner: Bool { role == .owner }
    var showsSetup: Bool { lastRole != .tenant && lastRole != .disabled }
    var offersRequest: Bool { lastRole == nil || lastRole == AccessRole.none }
    // A retired Admin may disconnect before the gate can return a new role.
    var canReplaceKey: Bool { phone != nil && !isOwner && !busy && pending == nil }
    var cooldownSeconds: Int { max(0, Int(ceil(cooldownUntil.timeIntervalSince(now())))) }
    var canManage: Bool { active && isOwner && revision != nil && !busy && pending == nil }
    var canRequestMovement: Bool { active && role.canMove && pedToken != 0 && !busy && pending == nil && cooldownSeconds == 0 }

    // The camera and system pickers can interrupt foreground authority. Keep only
    // the current selection alive, and discard results after leaving Add device.
    func beginImport() -> UUID? {
        guard canManage, draft == nil else { return nil }
        let id = UUID()
        currentImport = id
        message = ""
        return id
    }

    func cancelImport() { currentImport = nil }

    func finishImport(_ id: UUID, _ result: Result<JoinRequest, Error>) {
        guard currentImport == id else { return }
        currentImport = nil
        guard lastRole == .owner, draft == nil else { return }
        do {
            let request = try result.get()
            guard request.gate == trust?.id else { throw AccessError.invalid }
            draft = request
            message = ""
        } catch { message = error.localizedDescription }
    }

    func prepare(replace: Bool = false) {
        guard !busy, replace ? canReplaceKey : phone == nil else { return }
        do {
            let trust = try GateTrust.load()
            let identity = try DeviceIdentity.open(gate: trust.id, replace: replace)
            let key = "v2.\(trust.id.hex).\(identity.request.id.hex)"
            let existing = try PendingStore(scope: key).load()
            self.trust = trust
            cancelImport()
            phone = identity
            forgetAuthority()
            draft = nil
            scope = key
            lastConfirmed = defaults.string(forKey: key + ".last")
            if let number = defaults.object(forKey: key + ".role") as? NSNumber {
                lastRole = AccessRole(rawValue: number.uint8Value)
            } else {
                // Preserve the menu for phones upgraded from the text-only history.
                switch lastConfirmed?.components(separatedBy: " · ").first {
                case "Owner access": lastRole = .owner
                case "Pedestrian access": lastRole = .tenant
                case "Access disabled": lastRole = .disabled
                case "Access unavailable": lastRole = AccessRole.none
                default: lastRole = nil
                }
            }
            grace = defaults.bool(forKey: key + ".grace")
            pending = existing
            message = replace ? "A new key is ready. Share the new request with the Admin." : ""
        } catch {
            forgetAuthority()
            phone = nil
            scope = nil
            message = error.localizedDescription
        }
    }

    private func forgetAuthority() {
        role = .none
        legacyAvailable = false
        pedToken = 0
        roster = []
        revision = nil
        pages = DevicePages()
    }

    func sceneChanged(_ phase: ScenePhase) {
        active = phase == .active
        if active {
            prepare()
            if waitingForPermission { continueAccessCheck() }
        } else if phase != .inactive || !waitingForPermission {
            leaveForeground()
        }
    }

    func leaveForeground() {
        unconfirmedDevice = nil
        if checkedRole != nil { message = "" }
        cancel()
        forgetAuthority()
    }

    func cancel() {
        if waitingForPermission {
            permission.stop()
            waitingForPermission = false
            busy = false
            message = "Cancelled"
        }
        client?.cancel()
    }

    private func begin(_ action: PendingAction) throws {
        guard let scope, pending == nil else { throw AccessError("Resolve the previous operation first.") }
        try PendingStore(scope: scope).begin(action)
        pending = action
    }

    @discardableResult private func clearPending() -> Bool {
        guard let scope else { return false }
        do {
            try PendingStore(scope: scope).clear()
            pending = nil
            unconfirmedDevice = nil
            return true
        } catch {
            message = error.localizedDescription
            return false
        }
    }

    func clearMovementWarning() {
        guard !busy, pending == .movement else { return }
        clearPending()
    }

    func abandonManagementReminder() {
        guard !busy, pending != nil, pending != .movement else { return }
        if clearPending() {
            message = "Reminder cleared · Check settings"
        }
    }

    func checkAccess(includeDevices: Bool = false) {
        guard active, !busy else { return }
        self.includeDevices = includeDevices
        forgetAuthority()
        waitingForPermission = true
        busy = true
        if permission.authorization == .notDetermined {
            message = "Allow Bluetooth"
            permission.request { [weak self] in self?.continueAccessCheck() }
        } else {
            continueAccessCheck()
        }
    }

    // The permission callback and scene activation can arrive in either order.
    // Only this read-only check can survive the temporary interruption.
    private func continueAccessCheck() {
        let authorization = permission.authorization
        guard active, waitingForPermission, authorization != .notDetermined else { return }
        waitingForPermission = false
        permission.stop()
        busy = false
        switch authorization {
        case .allowedAlways: perform(.status)
        case .denied: message = "Allow Bluetooth in Settings"
        default: message = "Bluetooth restricted"
        }
    }

    func pedestrian() {
        guard canRequestMovement else { return }
        perform(.pedestrian(pedToken))
    }

    func refreshDevices() {
        guard !busy, isOwner else { return }
        // Show only the last confirmed switch positions while the complete list is read.
        revision = nil
        pages = DevicePages()
        perform(.list(cursor: 0, revision: 0))
    }

    func setLegacy(_ enabled: Bool, expected: UInt32) {
        guard active, canManage, legacyAvailable, revision == expected, grace != enabled else { return }
        perform(.setLegacy(enabled, expected))
    }

    func grant(_ request: JoinRequest, label: String, unit: String) {
        guard canManage, roster.count < Tenant.capacity, let revision, request == draft, request.id != phone?.request.id,
              !roster.contains(where: { $0.id == request.id }) else { return }
        perform(.grant(request, label, unit, revision))
    }

    func delete(_ device: Tenant) {
        guard canManage, let revision, roster.contains(device) else { return }
        perform(.delete(device.id, revision))
    }

    func setEnabled(_ enabled: Bool, for device: Tenant) {
        guard canManage, let revision, roster.contains(device), device.enabled != enabled else { return }
        unconfirmedDevice = device
        perform(.setEnabled(device.id, enabled, revision))
    }

    private func perform(_ action: AccessAction) {
        guard !busy, let trust, let phone else { return }
        let request = AccessRequest(action, gate: trust.id)
        do { _ = try request.frame() }
        catch { message = error.localizedDescription; return }
        let attempt = makeExchange()
        client = attempt
        if case .pedestrian = action { sendingMovement = true }
        busy = true
        message = "Connecting…"
        attempt.start(request, trust: trust, phone: phone, willSend: { [weak self] in
            guard let self else { throw AccessError("Connection ended.") }
            if let intent = PendingAction(action) { try self.begin(intent) }
            self.message = "Waiting…"
        }, completion: { [weak self, weak attempt] result in
            guard let self, self.client === attempt else { return }
            self.client = nil
            self.busy = false
            self.sendingMovement = false
            switch result {
            case .failure(let error):
                if self.pending == nil { self.unconfirmedDevice = nil }
                self.forgetAuthority()
                self.message = error.localizedDescription
            case .success(let receipt):
                self.accept(receipt, action: action)
            }
        })
    }

    private func record(_ summary: String, scope: String) {
        lastRole = role
        defaults.set(role.rawValue, forKey: scope + ".role")
        lastConfirmed = "\(summary) · \(Date().formatted(date: .abbreviated, time: .shortened))"
        defaults.set(lastConfirmed, forKey: scope + ".last")
    }

    private func recordLegacy(_ enabled: Bool, scope: String) {
        grace = enabled
        defaults.set(enabled, forKey: scope + ".grace")
    }

    private func accept(_ receipt: Receipt, action: AccessAction) {
        guard let scope else { return }
        guard receipt.result == .ok else {
            if PendingAction(action) != nil && receipt.result != .storage && !clearPending() { return }
            if receipt.result == .revoked { draft = nil }
            forgetAuthority()
            if receipt.role == .none && (receipt.result == .denied || receipt.result == .revoked) {
                unconfirmedDevice = nil
                record("Access unavailable", scope: scope)
            }
            message = receipt.result == .denied ? "No access yet. Ask your Admin." : receipt.result.message
            return
        }
        role = receipt.role
        pedToken = receipt.pedToken
        if !isOwner { unconfirmedDevice = nil; legacyAvailable = false; roster = []; revision = nil; pages = DevicePages(); draft = nil }
        let summary: String
        switch role {
        case .none: summary = "Access unavailable"
        case .tenant: summary = "Pedestrian access"
        case .disabled: summary = "Access disabled"
        case .owner: summary = "Admin access"
        }
        record(summary, scope: scope)

        switch action {
        case .status:
            legacyAvailable = isOwner && receipt.legacyAvailable
            recordLegacy(receipt.grace, scope: scope)
            message = role == .disabled ? "Access disabled" : "Access confirmed"
            checkedRole = role
            if isOwner && (includeDevices || (pending != nil && pending != .movement)) { refreshDevices() }
        case .pedestrian:
            cooldownUntil = now().addingTimeInterval(5)
            legacyAvailable = isOwner && receipt.legacyAvailable
            recordLegacy(receipt.grace, scope: scope)
            guard clearPending() else { return }
            message = ""
        case .setLegacy:
            // Keep any enrollment draft. Only a full readback can resolve the switch.
            refreshDevices()
        case .grant, .delete, .setEnabled:
            draft = nil
            refreshDevices()
        case .list:
            do {
                try pages.append(receipt)
                if let next = receipt.next {
                    perform(.list(cursor: next, revision: receipt.revision))
                    return
                }
                // Mutation receipts may be historical. Publish switch state only on complete readback.
                recordLegacy(receipt.grace, scope: scope)
                unconfirmedDevice = nil
                roster = pages.devices
                revision = pages.revision
                legacyAvailable = receipt.legacyAvailable
                if let pending, pending != .movement {
                    let legacy = legacyAvailable ? receipt.grace : nil
                    guard let outcome = pending.readback(roster, revision: receipt.revision, legacy: legacy) else {
                        message = "Check current settings"
                        return
                    }
                    guard clearPending() else { return }
                    message = outcome
                } else { message = "" }
            } catch {
                forgetAuthority()
                message = error.localizedDescription
            }
        }
    }
}
