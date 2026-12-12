#pragma once

#include <stdint.h>

namespace gate_access {

enum class Role : uint8_t { None, Tenant, Disabled, Owner };

}  // namespace gate_access
