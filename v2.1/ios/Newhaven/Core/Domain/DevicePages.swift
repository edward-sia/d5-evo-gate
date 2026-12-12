import Foundation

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
