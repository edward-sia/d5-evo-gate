#pragma once

#include <stdint.h>

namespace gate_access {

enum class Status : uint8_t { Ok, Denied, Invalid, NotFound, Full, Storage };

}  // namespace gate_access
