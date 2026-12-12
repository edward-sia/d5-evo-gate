import XCTest

@testable import NewhavenV2

final class BluetoothFramesTests: XCTestCase {
    func testPayloadRequiresBothWriteModesAndCapsAt244() {
        XCTAssertEqual(BluetoothFrames.payloadLimit(withoutResponse: 512, withResponse: 512), 244)
        XCTAssertEqual(BluetoothFrames.payloadLimit(withoutResponse: 80, withResponse: 200), 80)
        XCTAssertEqual(BluetoothFrames.payloadLimit(withoutResponse: 140, withResponse: 20), 20)
        XCTAssertNil(BluetoothFrames.payloadLimit(withoutResponse: 19, withResponse: 244))
        XCTAssertNil(BluetoothFrames.payloadLimit(withoutResponse: 244, withResponse: 19))
    }

    func testSmallAndLargePacketsUseIndependentOrderedSequences() throws {
        for limit in [20, 244] {
            var frames = BluetoothFrames()
            let input = Data(repeating: 0x7e, count: limit - 2) + Data([0x42])
            try frames.enqueue(input)
            let first = try frames.next(limit: limit)
            let second = try frames.next(limit: limit)
            XCTAssertEqual(first, Data([0, 1]) + input.dropLast())
            XCTAssertEqual(second, Data([0, 2, 0x42]))
            XCTAssertFalse(frames.hasPendingBytes)
            XCTAssertThrowsError(try frames.receive(second, limit: limit))
            XCTAssertEqual(try frames.receive(first, limit: limit), input.dropLast())
            XCTAssertThrowsError(try frames.receive(first, limit: limit))
            XCTAssertEqual(try frames.receive(second, limit: limit), Data([0x42]))
        }
    }

    func testPacketBoundsAndQueueTeardown() throws {
        var frames = BluetoothFrames()
        try frames.enqueue(Data(repeating: 0, count: 8192))
        XCTAssertThrowsError(try frames.enqueue(Data([1])))
        frames.clear()
        XCTAssertFalse(frames.hasPendingBytes)
        XCTAssertThrowsError(try frames.receive(Data([0, 1]), limit: 20))
        XCTAssertThrowsError(try frames.receive(Data([0, 1]) + Data(repeating: 1, count: 19), limit: 20))
        XCTAssertEqual(try frames.receive(Data([0, 1, 7]), limit: 20), Data([7]))
    }
}
