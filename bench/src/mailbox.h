#pragma once
#include <algorithm>
#include <stdint.h>
#include <string.h>

constexpr size_t maxFrameBytes = 244;

template<size_t capacity>
struct ByteQueue {
  uint8_t data[capacity]{};
  size_t used = 0;

  bool append(const uint8_t* bytes, size_t size) {
    if (size > capacity - used) return false;
    memcpy(data + used, bytes, size);
    used += size;
    return true;
  }

  size_t take(uint8_t* bytes, size_t limit) {
    size_t count = std::min(used, limit);
    memcpy(bytes, data, count);
    used -= count;
    memmove(data, data + count, used);
    return count;
  }
};

// The Bluetooth task can receive a burst during certificate verification.
// Limit queued TLS bytes independently of the negotiated frame size.
struct Mailbox {
  ByteQueue<4096> pending;
  size_t peak = 0;
  size_t limit = 0;
  uint16_t expected = 1;

  void reset() {
    pending.used = 0;
    peak = limit = 0;
    expected = 1;
  }

  bool submit(const uint8_t* bytes, size_t size) {
    if (size < 3) return false;
    const uint16_t sequence = (bytes[0] << 8) | bytes[1];
    if (!limit) {
      if (sequence != 0 || size != 3 || bytes[2] < 20 || bytes[2] > maxFrameBytes) return false;
      limit = bytes[2];
      return true;
    }
    if (!expected || sequence != expected || size > limit) return false;
    if (!pending.append(bytes + 2, size - 2)) return false;
    peak = std::max(peak, pending.used);
    ++expected;
    return true;
  }
};
