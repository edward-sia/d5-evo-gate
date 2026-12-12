#pragma once
#include <algorithm>
#include <stdint.h>
#include <string.h>

namespace transport {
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
}
