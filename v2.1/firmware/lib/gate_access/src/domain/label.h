#pragma once

#include <stddef.h>

namespace access_v2 {

constexpr size_t kMaxLabel = 48;
constexpr size_t kMaxUnit = 24;

bool isValidLabel(const char* text, size_t maxBytes, bool required);

}
