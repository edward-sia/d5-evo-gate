#pragma once
#include <domain/registry_state.h>

namespace access_v2 {
bool decodeDevice(const uint8_t* der, size_t size, Device& device);
bool hashBytes(const uint8_t* data, size_t size, Id& result);
}
