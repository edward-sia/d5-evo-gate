#pragma once
#include <stddef.h>
#include <stdint.h>

#if defined(D5_RADIO_BENCH) && (defined(D5_ENABLE_PED_OUTPUT) || defined(D5_LEGACY_COMPAT) || defined(D5_BENCH_CONTACT))
#error Radio trials must be isolated and 2.1 only
#endif
#if defined(D5_EXPANDED_PED) && (!defined(D5_ENABLE_PED_OUTPUT) || defined(D5_LEGACY_COMPAT) || defined(D5_BENCH_CONTACT))
#error Expanded service must be standard PED only
#endif

namespace radio {
// Wire 3 status and roster only. The normal dispatcher still checks the
// entire frame, authenticated actor, revision and role.
inline bool readOperation(const uint8_t* data, size_t size) {
  return size >= 4 && data[2] == 3 && (data[3] == 1 || data[3] == 2);
}
}
