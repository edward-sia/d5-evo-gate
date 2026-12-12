import XCTest
import SwiftUI

@testable import NewhavenV2

#if targetEnvironment(simulator)
final class ScreenTests: AccessTests {
    @MainActor func testNewhavenScreensRenderWithBundledArtwork() async throws {
        XCTAssertNotNil(UIImage(named: "NewhavenGate"))
        XCTAssertNotNil(UIImage(named: "NewhavenMark"))
        let exchange = FakeExchange()
        let initial = AccessModel()
        initial.prepare()
        let phone = try XCTUnwrap(initial.phone)
        let scope = "v2.\(phone.request.gate.hex).\(phone.request.id.hex)"
        for suffix in [".last", ".role", ".grace"] {
            UserDefaults.standard.removeObject(forKey: scope + suffix)
        }
        defer { try? PendingStore(scope: scope).clear() }
        let instant = Date()
        let model = AccessModel(permission: TestBluetoothPermission(), now: { instant }) { exchange }
        model.prepare()
        let scene = try XCTUnwrap(UIApplication.shared.connectedScenes.first as? UIWindowScene)
        let window = UIWindow(windowScene: scene)
        let host = UIHostingController(rootView: AnyView(EmptyView()))
        window.rootViewController = host
        window.isHidden = false
        defer { window.isHidden = true }
        func render(_ name: String, _ path: [GatePage], dark: Bool = false, large: Bool = false) async {
            host.traitOverrides.userInterfaceStyle = dark ? .dark : .light
            host.traitOverrides.preferredContentSizeCategory = large ? .accessibilityExtraLarge : .large
            host.updateTraitsIfNeeded()
            host.rootView = AnyView(NewhavenView(path: path).environmentObject(model).id(name))
            await Task.yield()
            host.view.layoutIfNeeded()
            let size = host.sizeThatFits(in: window.bounds.size)
            XCTAssertGreaterThan(size.width, 0, name)
            XCTAssertGreaterThan(size.height, 0, name)
            XCTAssertEqual(host.traitCollection.userInterfaceStyle, dark ? .dark : .light, name)
        }
        await render("Join", [])
        XCTAssertTrue(model.offersRequest)
        await render("Code", [.code])
        XCTAssertNoThrow(try RequestImage.render(phone.request, caption: false))
        model.checkAccess()
        exchange.reply(.owner, grace: false, available: true)
        await render("Ready", [])
        XCTAssertTrue(model.canRequestMovement)
        await render("Settings", [.settings])
        XCTAssertTrue(model.isOwner && model.legacyAvailable)
        await render("Legacy", [.settings, .legacy])
        await render("Phone", [.settings, .phone], large: true)
        await render("Setup", [.settings, .phone, .advanced, .setup])
        XCTAssertTrue(model.showsSetup)
        let tenant = Tenant(id: gate, label: "Alex’s iPhone", unit: "2", enabled: true, generation: 2)
        model.refreshDevices()
        exchange.reply(.owner, devices: [tenant], grace: false, available: true)
        let devices: [GatePage] = [.settings, .devices]
        await render("Devices", devices)
        XCTAssertEqual(model.roster, [tenant])
        await render("Add", devices + [.add])
        XCTAssertTrue(model.canManage)
        model.draft = try JoinRequest(gate: phone.request.gate, certificate: certificate())
        await render("Review", devices + [.add])
        model.draft = nil
        await render("Switch", devices + [.device(tenant.id)])
        XCTAssertEqual(model.roster.first?.enabled, true)
        await render("SwitchDark", devices + [.device(tenant.id)], dark: true)
        await render("ReadyDark", [], dark: true)
        model.setEnabled(false, for: tenant)
        await render("Updating", devices + [.device(tenant.id)])
        XCTAssertTrue(model.busy && !model.canManage)
        exchange.cancel()
        await render("Unconfirmed", devices + [.device(tenant.id)])
        XCTAssertEqual(model.unconfirmedDevice, tenant)
        model.checkAccess(includeDevices: true)
        exchange.reply(.owner, revision: 8, grace: false)
        let disabled = Tenant(id: gate, label: tenant.label, unit: tenant.unit, enabled: false, generation: 8)
        exchange.reply(.owner, revision: 8, devices: [disabled], grace: false)
        XCTAssertNil(model.pending)
        model.checkAccess()
        exchange.reply(.disabled, grace: false)
        await render("Disabled", [])
        XCTAssertFalse(model.canRequestMovement)
        model.checkAccess()
        exchange.reply(.tenant, grace: false)
        await render("TenantAdvanced", [.settings, .phone, .advanced])
        XCTAssertFalse(model.showsSetup)
        model.pedestrian()
        exchange.reply(.tenant, token: 0x100000002, grace: false)
        await render("Cooldown", [])
        XCTAssertEqual(model.cooldownSeconds, 5)
    }
}
#endif
