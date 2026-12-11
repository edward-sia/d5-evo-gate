#pragma once

#include <string.h>

#include "domain/device.h"

namespace testing {

inline gate_access::DeviceId id(uint8_t seed) {
  gate_access::DeviceId value;
  value.fill(seed);
  return value;
}

inline gate_access::Device device(uint8_t seed, const char* label = "Phone", const char* unit = "") {
  gate_access::Device d;
  gate_access::Device::create(id(seed), label, unit, d);
  return d;
}

inline gate_access::Device largestDevice(uint8_t seed) {
  char label[gate_access::kMaxLabelBytes + 1] = {};
  char unit[gate_access::kMaxUnitBytes + 1] = {};
  memset(label, 'L', gate_access::kMaxLabelBytes);
  memset(unit, 'U', gate_access::kMaxUnitBytes);
  return device(seed, label, unit);
}

}  // namespace testing
