#pragma once
// Test devices. IDs and certificate bytes are synthetic: the roster never
// parses certificates. The identity layer does that before building a Device.
#include <cstring>

#include "device.h"

namespace testing {

inline gate_access::DeviceId id(uint8_t seed) {
  gate_access::DeviceId value;
  value.fill(seed);
  return value;
}

inline gate_access::Device device(uint8_t seed, const char* label = "Phone", const char* unit = "") {
  const uint8_t certificate[] = {0x30, 0x03, 0x02, 0x01, seed};
  gate_access::Device d;
  gate_access::makeDevice(id(seed), certificate, sizeof(certificate), label, unit, d);
  return d;
}

// A device whose every field is as large as the roster allows.
inline gate_access::Device largestDevice(uint8_t seed) {
  uint8_t certificate[gate_access::kMaxCertificateBytes];
  memset(certificate, seed, sizeof(certificate));
  char label[gate_access::kMaxLabelBytes + 1];
  memset(label, 'L', gate_access::kMaxLabelBytes);
  label[gate_access::kMaxLabelBytes] = 0;
  char unit[gate_access::kMaxUnitBytes + 1];
  memset(unit, 'U', gate_access::kMaxUnitBytes);
  unit[gate_access::kMaxUnitBytes] = 0;
  gate_access::Device d;
  gate_access::makeDevice(id(seed), certificate, sizeof(certificate), label, unit, d);
  return d;
}

}  // namespace testing
