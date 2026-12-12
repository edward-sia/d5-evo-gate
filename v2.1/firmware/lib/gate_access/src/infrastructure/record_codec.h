#pragma once
#include "domain/registry_state.h"

#include <cstring>

namespace access_v2 {
constexpr uint8_t registryTag[] = {'D','5','R',2};
constexpr uint8_t movementTag[] = {'D','5','P',2};
constexpr size_t encodedDevice = 32 + 2 + kMaxDer + 1 + kMaxLabel + 1 + kMaxUnit;
constexpr size_t registryBytes = 4 + 32 + 4 + 1 + 32 + 3 +
    (1 + kMaxTenants) * (encodedDevice + 1 + 4) + kMaxRevoked * 32 + kMaxReceipts * (32 + 16 + 32 + 4);
constexpr size_t movementBytes = 4 + 32 + (kMaxTenants + 1) * (4 + 4 + 16);
constexpr size_t operationBytes = 4 + 32 + 32 + 16 + 4 + 1 + encodedDevice + 32;
static_assert(registryBytes == 16749 && movementBytes == 444, "Review 64 KiB NVS budget");

struct Writer {
  uint8_t* bytes;
  size_t capacity;
  size_t size = 0;

  Writer(uint8_t* buffer, size_t limit) : bytes(buffer), capacity(limit) {}

  bool put(const void* data, size_t length) {
    if (length > capacity - size) return false;
    if (bytes) memcpy(bytes + size, data, length);
    size += length;
    return true;
  }
  template<size_t N> bool put(const std::array<uint8_t, N>& data) {
    return put(data.data(), N);
  }
  bool byte(uint8_t value) { return put(&value, 1); }
  bool revision(Revision value) {
    return byte(value >> 24) && byte(value >> 16) && byte(value >> 8) && byte(value);
  }
  bool text(const char* value) {
    const size_t length = strlen(value);
    return byte(length) && put(value, length);
  }
  bool device(const Device& d) {
    return validDevice(d) && put(d.id) && byte(d.derSize >> 8) && byte(d.derSize) &&
           put(d.der, d.derSize) && text(d.label) && text(d.unit);
  }
  bool member(const Device& d) {
    return device(d) && byte(d.enabled) && revision(d.generation);
  }
};

struct Reader {
  const uint8_t* bytes;
  size_t left;

  bool get(void* out, size_t size) {
    if (size > left) return false;
    memcpy(out, bytes, size);
    bytes += size;
    left -= size;
    return true;
  }
  template<size_t N> bool get(std::array<uint8_t, N>& value) {
    return get(value.data(), N);
  }
  bool byte(uint8_t& value) { return get(&value, 1); }
  bool revision(Revision& value) {
    uint8_t b[4];
    if (!get(b, sizeof(b))) return false;
    value = (uint32_t(b[0]) << 24) | (uint32_t(b[1]) << 16) | (uint32_t(b[2]) << 8) | b[3];
    return true;
  }
  template<size_t N> bool text(char (&value)[N]) {
    uint8_t length;
    if (!byte(length) || length >= N || !get(value, length) || memchr(value, 0, length)) return false;
    value[length] = 0;
    return true;
  }
  bool device(Device& d) {
    uint8_t high, low;
    if (!get(d.id) || !byte(high) || !byte(low)) return false;
    d.derSize = (uint16_t(high) << 8) | low;
    return d.derSize <= kMaxDer && get(d.der, d.derSize) && text(d.label) && text(d.unit) && validDevice(d);
  }
  bool member(Device& d, Revision current) {
    uint8_t enabled;
    if (!device(d) || !byte(enabled) || enabled > 1 ||
        !revision(d.generation) || !d.generation || d.generation > current) return false;
    d.enabled = enabled != 0;
    return true;
  }
  bool header(const uint8_t (&tag)[4], const Id& gate) {
    uint8_t actual[4];
    Id id;
    return get(actual, 4) && !memcmp(actual, tag, 4) && get(id) && id == gate;
  }
};

bool encode(Writer& writer, const State& state);
bool decode(Reader& reader, State& state);
bool encodeHistory(Writer& writer, const Id& gate, const History& history);
bool decodeHistory(Reader& reader, const State& state, History& history);
}
