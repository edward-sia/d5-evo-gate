#pragma once

#include <array>
#include <stddef.h>
#include <stdint.h>

namespace gate_access {

// SHA-256 of the phone's DER SubjectPublicKeyInfo. The identity layer derives
// it from a verified certificate. The roster only compares it.
using DeviceId = std::array<uint8_t, 32>;

// Counts saved roster changes. Starts at 1 when the Owner is set up.
using Revision = uint32_t;

constexpr size_t kMaxCertificateBytes = 768;
constexpr size_t kMaxLabelBytes = 48;
constexpr size_t kMaxUnitBytes = 24;
constexpr size_t kMaxTenants = 16;

enum class Status : uint8_t {
  Ok,
  Denied,    // The actor may not do this.
  Invalid,   // The request breaks a roster rule.
  NotFound,  // The target device is not on the roster.
  Full,      // No room for another tenant, or no revisions left.
  Storage,   // The roster could not be read or saved.
};

enum class Role : uint8_t { None, Tenant, Disabled, Owner };

// A phone as the gate stores it. The identity layer checks the certificate
// and derives `id` from its public key before it builds one of these.
struct Device {
  DeviceId id;
  uint16_t certificateSize;
  uint8_t certificate[kMaxCertificateBytes];
  char label[kMaxLabelBytes + 1];  // Required. Shown in the device list.
  char unit[kMaxUnitBytes + 1];    // Optional. For example "2B".
};

struct Tenant {
  Device device;
  bool enabled;
};

bool isZero(const DeviceId& id);

// Text a person reads in the device list. It must be valid UTF-8 of at most
// `maxBytes` bytes with no leading or trailing space. Control characters and
// the bidi marks that can hide or reorder text are refused: U+061C, U+200E,
// U+200F, U+202A to U+202E, and U+2066 to U+2069.
bool isValidText(const char* text, size_t maxBytes, bool required);

bool isValidDevice(const Device& device);
bool sameDevice(const Device& a, const Device& b);

// Fills `out` and returns true only when every field is valid.
bool makeDevice(const DeviceId& id, const uint8_t* certificate, size_t certificateSize,
                const char* label, const char* unit, Device& out);

}  // namespace gate_access
