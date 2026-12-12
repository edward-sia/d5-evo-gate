#pragma once

#include <array>
#include <stdint.h>

namespace gate_access {

using DeviceId = std::array<uint8_t, 32>;

inline bool isZero(const DeviceId& id) {
  for (uint8_t byte : id) {
    if (byte) return false;
  }
  return true;
}

}  // namespace gate_access
