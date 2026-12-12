#pragma once
#include "protocol.h"
#include <cstring>

namespace access_v2 {
namespace setup_line {
inline int nibble(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  return -1;
}

inline bool decode(const char* text, uint8_t* bytes, size_t size) {
  if (!text || strlen(text) != size * 2) return false;
  for (size_t i = 0; i < size; ++i) {
    int a = nibble(text[i * 2]), b = nibble(text[i * 2 + 1]);
    if (a < 0 || b < 0) return false;
    bytes[i] = (a << 4) | b;
  }
  return true;
}

inline bool verifier(const char* text, Id& result) {
  Id secret{};
  bool ok = decode(text, secret.data(), secret.size()) && secret != Id{} &&
            hashBytes(secret.data(), secret.size(), result);
  volatile uint8_t* wipe = secret.data();
  for (size_t i = 0; i < secret.size(); ++i) wipe[i] = 0;
  return ok;
}

}

}
