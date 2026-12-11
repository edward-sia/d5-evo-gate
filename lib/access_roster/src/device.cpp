#include "device.h"

#include <cstring>

namespace gate_access {
namespace {

bool isForbidden(uint32_t codePoint) {
  const bool control = codePoint < 0x20 || (codePoint >= 0x7f && codePoint <= 0x9f);
  const bool bidi = codePoint == 0x061c || codePoint == 0x200e || codePoint == 0x200f ||
                    (codePoint >= 0x202a && codePoint <= 0x202e) ||
                    (codePoint >= 0x2066 && codePoint <= 0x2069);
  return control || bidi;
}

// Reads one UTF-8 sequence starting at `text[i]` and advances `i`.
// Returns false for malformed, overlong or surrogate encodings.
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

bool isZero(const DeviceId& id) {
  for (uint8_t b : id) {
    if (b) return false;
  }
  return true;
}

bool isValidText(const char* text, size_t maxBytes, bool required) {
  if (!text) return false;
  const void* end = memchr(text, 0, maxBytes + 1);
  if (!end) return false;  // Longer than maxBytes.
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

bool isValidDevice(const Device& device) {
  return !isZero(device.id) && device.certificateSize > 0 &&
         device.certificateSize <= kMaxCertificateBytes &&
         isValidText(device.label, kMaxLabelBytes, true) &&
         isValidText(device.unit, kMaxUnitBytes, false);
}

bool sameDevice(const Device& a, const Device& b) {
  return a.id == b.id && a.certificateSize == b.certificateSize &&
         memcmp(a.certificate, b.certificate, a.certificateSize) == 0 &&
         strcmp(a.label, b.label) == 0 && strcmp(a.unit, b.unit) == 0;
}

bool makeDevice(const DeviceId& id, const uint8_t* certificate, size_t certificateSize,
                const char* label, const char* unit, Device& out) {
  out = Device();
  if (!certificate || certificateSize == 0 || certificateSize > kMaxCertificateBytes ||
      !isValidText(label, kMaxLabelBytes, true) || !isValidText(unit, kMaxUnitBytes, false)) {
    return false;
  }
  out.id = id;
  out.certificateSize = static_cast<uint16_t>(certificateSize);
  memcpy(out.certificate, certificate, certificateSize);
  strcpy(out.label, label);
  strcpy(out.unit, unit);
  return isValidDevice(out);
}

}  // namespace gate_access
