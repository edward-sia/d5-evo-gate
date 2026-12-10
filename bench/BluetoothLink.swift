import CoreBluetooth
import Foundation

final class BluetoothLink: NSObject, CBCentralManagerDelegate, CBPeripheralDelegate {
    private let service = CBUUID(string: "92021860-b1b9-4554-90bd-579882a31220")
    private let inputID = CBUUID(string: "92021861-b1b9-4554-90bd-579882a31220")
    private let outputID = CBUUID(string: "92021862-b1b9-4554-90bd-579882a31220")
    private var input: CBCharacteristic?
    private var limit = 20
    private var writing = false
    private var ready = false
    private var central: CBCentralManager!
    private var board: CBPeripheral?
    private var outgoing = Data()
    private var sendSequence: UInt16 = 1
    private var receiveSequence: UInt16 = 1

    private let requested: Int
    private var active = true
    var onReceive: (Data) -> Void = { _ in }
    var onLimit: (Int) -> Void = { _ in }
    var onError: (String) -> Void = { _ in }

    init(limit: Int) { requested = limit }

    func start() {
        central = CBCentralManager(delegate: self, queue: .main)
    }

    func enqueue(_ bytes: Data) {
        guard active else { return }
        guard outgoing.count + bytes.count <= 8192 else { return fail("Input limit exceeded") }
        outgoing.append(bytes)
        sendNext()
    }

    func stop() {
        active = false
        ready = false
        central?.delegate = nil
        if central?.state == .poweredOn { central.stopScan() }
        board?.delegate = nil
        if let board { central?.cancelPeripheralConnection(board) }
        board = nil
        input = nil
        outgoing.removeAll()
    }

    private func fail(_ message: String) {
        guard active else { return }
        stop()
        onError(message)
    }

    func centralManagerDidUpdateState(_ central: CBCentralManager) {
        switch central.state {
        case .poweredOn: central.scanForPeripherals(withServices: [service])
        case .unknown, .resetting: break
        default: fail("Mac Bluetooth is unavailable. Check power and Bluetooth permission.")
        }
    }

    func centralManager(_ central: CBCentralManager, didDiscover peripheral: CBPeripheral,
                        advertisementData: [String: Any], rssi RSSI: NSNumber) {
        guard board == nil else { return }
        central.stopScan()
        board = peripheral
        peripheral.delegate = self
        central.connect(peripheral)
    }

    func centralManager(_ central: CBCentralManager, didConnect peripheral: CBPeripheral) {
        peripheral.discoverServices([service])
    }

    func centralManager(_ central: CBCentralManager, didFailToConnect peripheral: CBPeripheral,
                        error: Error?) { fail("Bluetooth connection failed") }

    func centralManager(_ central: CBCentralManager, didDisconnectPeripheral peripheral: CBPeripheral,
                        error: Error?) { fail("Bluetooth disconnected before acknowledgement") }

    func peripheral(_ peripheral: CBPeripheral, didDiscoverServices error: Error?) {
        guard error == nil, let found = peripheral.services?.first(where: { $0.uuid == service })
        else { return fail("Bluetooth service unavailable") }
        peripheral.discoverCharacteristics([inputID, outputID], for: found)
    }

    func peripheral(_ peripheral: CBPeripheral, didDiscoverCharacteristicsFor service: CBService,
                    error: Error?) {
        guard error == nil,
              let request = service.characteristics?.first(where: { $0.uuid == inputID }),
              let reply = service.characteristics?.first(where: { $0.uuid == outputID }),
              request.properties.contains(.write), reply.properties.contains(.indicate)
        else { return fail("Bluetooth characteristics unavailable") }
        // The with-response limit can include long writes. Stay within one ATT packet.
        guard (20...244).contains(requested)
        else { return fail("D5_BENCH_FRAME_BYTES must be 20 through 244") }
        limit = min(requested, peripheral.maximumWriteValueLength(for: .withoutResponse),
                    peripheral.maximumWriteValueLength(for: .withResponse))
        guard limit >= 20 else { return fail("Insufficient ATT payload") }
        input = request
        peripheral.setNotifyValue(true, for: reply)
    }

    func peripheral(_ peripheral: CBPeripheral, didUpdateNotificationStateFor channel: CBCharacteristic,
                    error: Error?) {
        guard error == nil, channel.uuid == outputID, channel.isNotifying, let input, !ready
        else { return fail("Bluetooth indication subscription failed") }
        onLimit(limit)
        ready = true
        writing = true
        peripheral.writeValue(Data([0, 0, UInt8(limit)]), for: input, type: .withResponse)
    }

    private func sendNext() {
        guard ready, !writing, !outgoing.isEmpty, let board, let input else { return }
        guard sendSequence < UInt16.max else { return fail("Write sequence exhausted") }
        var frame = Data([UInt8(sendSequence >> 8), UInt8(truncatingIfNeeded: sendSequence)])
        let count = min(limit - 2, outgoing.count)
        frame.append(outgoing.prefix(count))
        outgoing.removeFirst(count)
        sendSequence += 1
        writing = true
        board.writeValue(frame, for: input, type: .withResponse)
    }

    func peripheral(_ peripheral: CBPeripheral, didWriteValueFor channel: CBCharacteristic,
                    error: Error?) {
        guard error == nil, channel.uuid == inputID, writing else { return fail("Bluetooth write failed") }
        writing = false
        sendNext()
    }

    func peripheral(_ peripheral: CBPeripheral, didUpdateValueFor channel: CBCharacteristic,
                    error: Error?) {
        guard error == nil, channel.uuid == outputID, ready,
              let frame = channel.value, (3...limit).contains(frame.count)
        else { return fail("Invalid Bluetooth reply") }
        let received = UInt16(frame[0]) << 8 | UInt16(frame[1])
        guard received == receiveSequence, receiveSequence < UInt16.max else {
            return fail("Bluetooth sequence mismatch, expected \(receiveSequence), received \(received)")
        }
        receiveSequence += 1
        onReceive(Data(frame.dropFirst(2)))
    }
}
