#pragma once

#include "roster.h"

namespace gate_access {

// Saved roster layout, version 1. All integers are big-endian.
//
//   'N' 'H' 'R' 0x01           magic and version
//   revision        u32        never 0
//   owner           device
//   tenant count    u8         at most kMaxTenants
//   tenants         (device, enabled u8) * count
//
//   device = id[32] | certificate size u16 | certificate
//          | label size u8 | label | unit size u8 | unit
constexpr size_t kEncodedDeviceMaxBytes =
    32 + 2 + kMaxCertificateBytes + 1 + kMaxLabelBytes + 1 + kMaxUnitBytes;
constexpr size_t kEncodedRosterMaxBytes =
    4 + 4 + kEncodedDeviceMaxBytes + 1 + kMaxTenants * (kEncodedDeviceMaxBytes + 1);

// Returns 0 for a roster that is not provisioned or not consistent.
size_t encodedRosterSize(const Roster& roster);

// Returns the number of bytes written, or 0 if the roster cannot be saved or
// `capacity` is too small.
size_t encodeRoster(const Roster& roster, uint8_t* out, size_t capacity);

// Returns true only for a complete, consistent version 1 roster. On failure
// `out` is cleared, so a damaged record never grants access.
bool decodeRoster(const uint8_t* bytes, size_t size, Roster& out);

}  // namespace gate_access
