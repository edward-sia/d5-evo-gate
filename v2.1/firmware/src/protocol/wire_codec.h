#pragma once
#include "protocol.h"
#include <algorithm>
#include <cstring>

namespace access_v2 {
namespace wire {
enum Operation : uint8_t { StatusQuery = 1, List = 2, Grant = 3, Delete = 4, Ped = 5, SetEnabled = 6, SetLegacy = 7 };
constexpr size_t headerSize = 56;
constexpr uint8_t wireVersion = 3;
constexpr size_t replyHeader = 35;
inline uint16_t read16(const uint8_t* p) { return (uint16_t(p[0]) << 8) | p[1]; }
inline void write16(uint8_t* p, uint16_t n) { p[0] = n >> 8; p[1] = n; }
inline Revision read32(const uint8_t* p) { return (Revision(read16(p)) << 16) | read16(p + 2); }

inline void write32(uint8_t* p, uint32_t value) {
  write16(p, value >> 16);
  write16(p + 2, value);
}

inline bool readText(const uint8_t*& p, const uint8_t* end, char* dest, size_t capacity) {
  if (p == end) return false;
  size_t n = *p++;
  if (n >= capacity || n > size_t(end - p) || memchr(p, 0, n)) return false;
  memcpy(dest, p, n);
  dest[n] = 0;
  p += n;
  return true;
}

inline uint8_t* writeText(uint8_t* p, const char* value) {
  size_t size = strlen(value);
  *p++ = size;
  memcpy(p, value, size);
  return p + size;
}

inline Status listPage(const State& state, Revision expected, uint16_t cursor, uint8_t* out, size_t& size) {
  if ((cursor && !expected) || (expected && expected != state.revision)) return Status::Stale;
  if (cursor > state.tenantCount) return Status::Invalid;
  size_t count = std::min<size_t>(4, state.tenantCount - cursor);
  write16(out, cursor + count == state.tenantCount ? 0xffff : cursor + count);
  out[2] = count;
  auto* p = out + 3;
  for (size_t i = cursor; i < cursor + count; ++i) {
    const auto& device = state.tenants[i];
    memcpy(p, device.id.data(), 32);
    p[32] = device.enabled ? 1 : 0;
    write32(p + 33, device.generation);
    p = writeText(p + 37, device.label);
    p = writeText(p, device.unit);
  }
  size = p - out;
  return Status::Ok;
}

inline bool parseGrant(const uint8_t* p, const uint8_t* end, Device& tenant) {
  if (end - p < 2) return false;
  const size_t length = read16(p);
  p += 2;
  if (length > size_t(end - p) || !decodeDevice(p, length, tenant)) return false;
  p += length;
  return readText(p, end, tenant.label, sizeof(tenant.label)) &&
         readText(p, end, tenant.unit, sizeof(tenant.unit)) && p == end;
}

inline size_t encodeReply(uint8_t* response, uint8_t op, const RequestId& request,
                          const Result& result, Role role, size_t written,
                          Registry& registry, const Id& actor, bool configured) {
  write16(response, replyHeader - 2 + written);
  response[2] = wireVersion;
  response[3] = op;
  memcpy(response + 4, request.data(), request.size());
  write32(response + 20, result.revision);
  response[24] = static_cast<uint8_t>(result.status);
  response[25] = static_cast<uint8_t>(role);
  response[26] = role != Role::None && registry.legacyActive(configured) ? 1 : 0;
  if (role == Role::Owner && registry.canSetLegacy(configured)) response[26] |= 2;
  const uint64_t token = result.status == Status::Ok ? registry.pedToken(actor) : 0;
  write32(response + 27, token >> 32);
  write32(response + 31, token);
  return replyHeader + written;
}
}
}
