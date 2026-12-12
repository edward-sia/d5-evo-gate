#include "domain/label.h"

#include <stdint.h>
#include <string.h>

namespace gate_access {
namespace {

bool isForbidden(uint32_t codePoint) {
  const bool control = codePoint < 0x20 || (codePoint >= 0x7f && codePoint <= 0x9f);
  const bool bidi = codePoint == 0x061c || codePoint == 0x200e || codePoint == 0x200f ||
                    (codePoint >= 0x202a && codePoint <= 0x202e) ||
                    (codePoint >= 0x2066 && codePoint <= 0x2069);
  return control || bidi;
}

bool nextCodePoint(const uint8_t* text, size_t length, size_t& i, uint32_t& codePoint) {
  const uint8_t lead = text[i++];
  size_t trailing;
  uint32_t minimum;
  if (lead < 0x80) {
    codePoint = lead;
    return true;
  } else if (lead >= 0xc2 && lead <= 0xdf) {
    codePoint = lead & 0x1f;
    trailing = 1;
    minimum = 0x80;
  } else if (lead >= 0xe0 && lead <= 0xef) {
    codePoint = lead & 0x0f;
    trailing = 2;
    minimum = 0x800;
  } else if (lead >= 0xf0 && lead <= 0xf4) {
    codePoint = lead & 0x07;
    trailing = 3;
    minimum = 0x10000;
  } else {
    return false;
  }
  for (size_t n = 0; n < trailing; ++n) {
    if (i >= length || (text[i] & 0xc0) != 0x80) return false;
    codePoint = (codePoint << 6) | (text[i++] & 0x3f);
  }
  const bool surrogate = codePoint >= 0xd800 && codePoint <= 0xdfff;
  return codePoint >= minimum && codePoint <= 0x10ffff && !surrogate;
}

}  // namespace

bool isValidLabel(const char* text, size_t maxBytes, bool required) {
  if (!text) return false;
  const void* end = memchr(text, 0, maxBytes + 1);
  if (!end) return false;
  const size_t length = static_cast<const char*>(end) - text;
  if (length == 0) return !required;
  if (text[0] == ' ' || text[length - 1] == ' ') return false;

  const uint8_t* bytes = reinterpret_cast<const uint8_t*>(text);
  size_t i = 0;
  while (i < length) {
    uint32_t codePoint;
    if (!nextCodePoint(bytes, length, i, codePoint) || isForbidden(codePoint)) return false;
  }
  return true;
}

}  // namespace gate_access
