#pragma once

#include <stddef.h>

namespace gate_access {

constexpr size_t kMaxLabelBytes = 48;
constexpr size_t kMaxUnitBytes = 24;

bool isValidLabel(const char* text, size_t maxBytes, bool required);

}  // namespace gate_access
