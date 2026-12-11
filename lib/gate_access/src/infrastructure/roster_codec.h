#pragma once

#include <stddef.h>
#include <stdint.h>

#include "domain/roster.h"

namespace gate_access {

constexpr size_t kMaxEncodedDeviceBytes = 32 + 1 + kMaxLabelBytes + 1 + kMaxUnitBytes;
constexpr size_t kMaxEncodedRosterBytes = 4 + kMaxEncodedDeviceBytes + 1 + kMaxTenants * (kMaxEncodedDeviceBytes + 1);

size_t encodeRoster(const Roster& roster, uint8_t* out, size_t capacity);
bool decodeRoster(const uint8_t* bytes, size_t size, Roster& out);

}  // namespace gate_access
