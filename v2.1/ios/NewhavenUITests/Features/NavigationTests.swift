import XCTest

@MainActor
final class NavigationTests: XCTestCase {
    private func checkAccess(as role: String) -> XCUIApplication {
        continueAfterFailure = false
        let app = XCUIApplication()
        app.launchEnvironment["TEST_ROLE"] = role
        app.launchArguments = ["-AppleLanguages", "(en)", "-AppleLocale", "en_US"]
        app.launch()
        let check = app.buttons["Check access"]
        XCTAssertTrue(check.waitForExistence(timeout: 10))
        check.tap()
        return app
    }

    private func button(_ label: String, in app: XCUIApplication) -> XCUIElement {
        app.buttons.matching(NSPredicate(format: "label BEGINSWITH %@", label)).firstMatch
    }

    func testOwnerCanRefreshDevicesAndCancelDeletion() {
        let app = checkAccess(as: "owner")
        XCTAssertTrue(app.buttons["Pedestrian"].waitForExistence(timeout: 5))
        app.buttons["Settings"].tap()
        XCTAssertTrue(button("Legacy access", in: app).exists)
        app.buttons["Devices"].tap()
        XCTAssertTrue(app.buttons["Add device"].isEnabled)
        XCTAssertTrue(button("Alex", in: app).waitForExistence(timeout: 5))
        let newDevice = button("Sam", in: app)
        XCTAssertFalse(newDevice.exists)
        app.buttons["Refresh"].tap()
        XCTAssertTrue(newDevice.waitForExistence(timeout: 5))
        newDevice.tap()
        XCTAssertTrue(app.staticTexts["Sam"].exists)
        app.buttons["Delete device"].tap()
        app.alerts["Delete device?"].buttons["Cancel"].tap()
        XCTAssertTrue(app.buttons["Delete device"].isEnabled)
        app.buttons["Devices"].tap()
        XCTAssertTrue(button("Alex", in: app).exists)
        XCTAssertTrue(newDevice.exists)
    }

    func testTenantCanViewPhoneWithoutAdminControls() {
        let app = checkAccess(as: "tenant")
        XCTAssertTrue(app.buttons["Pedestrian"].waitForExistence(timeout: 5))
        app.buttons["Settings"].tap()
        let phone = button("This phone", in: app)
        XCTAssertTrue(phone.waitForExistence(timeout: 5))
        XCTAssertFalse(app.buttons["Devices"].exists)
        XCTAssertFalse(button("Legacy access", in: app).exists)
        phone.tap()
        XCTAssertTrue(app.staticTexts["Tenant"].exists)
        app.buttons["Advanced"].tap()
        XCTAssertTrue(app.buttons["Replace phone key"].exists)
        XCTAssertFalse(app.buttons["Admin setup & recovery"].exists)
    }

    func testDisabledPhoneHasNoPedestrianAction() {
        let app = checkAccess(as: "disabled")
        XCTAssertTrue(app.staticTexts["Access disabled"].waitForExistence(timeout: 5))
        XCTAssertTrue(app.buttons["Check access"].isEnabled)
        XCTAssertFalse(app.buttons["Pedestrian"].exists)
    }
}
