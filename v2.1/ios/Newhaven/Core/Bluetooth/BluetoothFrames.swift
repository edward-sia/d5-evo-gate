import Foundation

struct BluetoothFrames {
    private var outgoing = Data()
    private var sendSequence: UInt16 = 1
    private var receiveSequence: UInt16 = 1

    static func payloadLimit(withoutResponse: Int, withResponse: Int) -> Int? {
        let limit = min(244, withoutResponse, withResponse)
        return limit >= 20 ? limit : nil
    }

    var hasPendingBytes: Bool { !outgoing.isEmpty }

    mutating func clear() { outgoing.removeAll() }

    mutating func enqueue(_ bytes: Data) throws {
        guard outgoing.count + bytes.count <= 8192 else { throw AccessError("Input limit exceeded") }
        outgoing.append(bytes)
    }

    mutating func next(limit: Int) throws -> Data {
        guard sendSequence < UInt16.max else { throw AccessError("Write sequence exhausted") }
        var frame = Data([UInt8(sendSequence >> 8), UInt8(truncatingIfNeeded: sendSequence)])
        let count = min(limit - 2, outgoing.count)
        frame.append(outgoing.prefix(count))
        outgoing.removeFirst(count)
        sendSequence += 1
        return frame
    }

    mutating func receive(_ frame: Data, limit: Int) throws -> Data {
        guard (3...limit).contains(frame.count) else { throw AccessError("Invalid Bluetooth reply") }
        let received = UInt16(frame[0]) << 8 | UInt16(frame[1])
        guard received == receiveSequence, receiveSequence < UInt16.max else {
            throw AccessError("Bluetooth sequence mismatch, expected \(receiveSequence), received \(received)")
        }
        receiveSequence += 1
        return Data(frame.dropFirst(2))
    }
}
