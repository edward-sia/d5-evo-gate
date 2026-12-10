#include "protocol.h"
#include <algorithm>
#include <cstring>

namespace access_v2 {
namespace {
enum Operation : uint8_t { StatusQuery = 1, List = 2, Grant = 3, Delete = 4, Ped = 5, SetEnabled = 6, SetLegacy = 7 };
constexpr size_t headerSize = 56;  // Includes the two-byte length.
constexpr uint8_t wireVersion = 3;
constexpr size_t replyHeader = 35;
uint16_t read16(const uint8_t* p) { return (uint16_t(p[0]) << 8) | p[1]; }
void write16(uint8_t* p, uint16_t n) { p[0] = n >> 8; p[1] = n; }
Revision read32(const uint8_t* p) { return (Revision(read16(p)) << 16) | read16(p + 2); }

void write32(uint8_t* p, uint32_t value) {
  write16(p, value >> 16);
  write16(p + 2, value);
}

bool sameVerifier(const Id& a, const Id& b) {
  volatile uint8_t difference = 0;
  for (size_t i = 0; i < a.size(); ++i) difference = difference | (a[i] ^ b[i]);
  return difference == 0;
}

bool readText(const uint8_t*& p, const uint8_t* end, char* dest, size_t capacity) {
  if (p == end) return false;
  size_t n = *p++;
  if (n >= capacity || n > size_t(end - p) || memchr(p, 0, n)) return false;
  memcpy(dest, p, n);
  dest[n] = 0;
  p += n;
  return true;  // Registry validates UTF-8 and label policy.
}

uint8_t* writeText(uint8_t* p, const char* value) {
  size_t size = strlen(value);
  *p++ = size;
  memcpy(p, value, size);
  return p + size;
}

Status listPage(const State& state, Revision expected, uint16_t cursor, uint8_t* out, size_t& size) {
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

bool parseGrant(const uint8_t* p, const uint8_t* end, Device& tenant) {
  if (end - p < 2) return false;
  const size_t length = read16(p);
  p += 2;
  if (length > size_t(end - p) || !decodeDevice(p, length, tenant)) return false;
  p += length;
  return readText(p, end, tenant.label, sizeof(tenant.label)) &&
         readText(p, end, tenant.unit, sizeof(tenant.unit)) && p == end;
}
}  // namespace

void Setup::cancel() {
  active_ = false;
  committed_ = false;
  owner_ = Device{};
  next_.fill(0);
  previous_.fill(0);
  request_.fill(0);
}

const Device* Setup::pending(uint32_t now) {
  if (active_ && uint32_t(now - started_) >= 120000) cancel();
  return active_ ? &owner_ : nullptr;
}

bool Setup::stage(Registry& registry, const Device& owner, const Id& nextVerifier,
                  const Id* previousVerifier, const RequestId& request, uint32_t now) {
  if (pending(now) || nextVerifier == Id{} || request == RequestId{}) return false;
  const auto* state = registry.state();
  if (previousVerifier) {
    if (!state || !registry.canRotateOwner() || !sameVerifier(*previousVerifier, state->recoveryVerifier) ||
        sameVerifier(*previousVerifier, nextVerifier) || registry.device(owner.id) ||
        registry.isRevoked(owner.id)) return false;
    previous_ = *previousVerifier;
  } else if (!registry.canProvision()) {
    return false;
  }
  owner_ = owner;
  next_ = nextVerifier;
  request_ = request;
  revision_ = state ? state->revision : 0;
  recovery_ = previousVerifier != nullptr;
  started_ = now;
  active_ = true;
  return true;
}

Result Setup::prove(Registry& registry, const Id& gate, const Id& actor, uint32_t now) {
  if (!pending(now) || actor != owner_.id) return {Status::Denied, 0};
  Result result = recovery_
      ? registry.recover(previous_, request_, revision_, owner_, next_)
      : registry.provision(gate, owner_, next_);
  cancel();
  committed_ = result.status == Status::Ok;
  return result;
}

size_t dispatch(Registry& registry, Setup& setup, Output& output, const Id& gate,
                const Id& actor, uint32_t now, const uint8_t* frame, size_t size,
                uint8_t* response) {
  if (size < headerSize || size > requestLimit) return 0;
  const uint8_t op = frame[3];
  RequestId request{};
  memcpy(request.data(), frame + 4, request.size());
  const Revision expected = read32(frame + 20);
  const auto* payload = frame + headerSize;
  const size_t length = size - headerSize;
  auto* out = response + replyHeader;
  size_t written = 0;
  auto role = registry.role(actor);
  Revision revision = role == Role::None ? 0 : registry.state()->revision;
  Result result{Status::Invalid, revision};
  const bool configured = output.legacyConfigured();
  const bool valid = read16(frame) == size - 2 && frame[2] == wireVersion && request != RequestId{} &&
                     memcmp(frame + 24, gate.data(), gate.size()) == 0 &&
                     (op != SetLegacy || (expected && length == 1 && payload[0] <= 1));
  if (valid && role == Role::None) {
    result = op == StatusQuery && !length && !expected
        ? setup.prove(registry, gate, actor, now) : Result{Status::Denied, 0};
  } else if (valid && op == StatusQuery && !length && !expected) {
    result.status = Status::Ok;
  } else if (valid && role == Role::Disabled) {
    result.status = Status::Denied;
  } else if (valid && op == Ped && length == 8 && !expected) {
    const uint64_t token = (uint64_t(read32(payload)) << 32) | read32(payload + 4);
    if (!output.ready()) result.status = Status::Busy;
    else {
      result = registry.acceptPed(actor, request, token);
      // The worker serializes authority changes. Confirm the same grant still
      // owns the reservation before output. Never retry an uncertain pulse.
      if (result.status == Status::Ok) {
        if (registry.role(actor) != role || registry.pedToken(actor) != token + 1)
          result.status = Status::Denied;
        else if (!output.pulse()) result.status = Status::Busy;
      }
    }
  } else if (valid && role != Role::Owner) {
    result.status = Status::Denied;
  } else if (valid && op == List && length == 2) {
    result.status = listPage(*registry.state(), expected, read16(payload), out, written);
  } else if (valid && op == Grant) {
    Device tenant{};
    if (parseGrant(payload, frame + size, tenant)) {
      result = registry.grant(actor, request, expected, tenant);
      if (result.status == Status::Ok) {
        memcpy(out, tenant.id.data(), tenant.id.size());
        written = tenant.id.size();
      }
    }
  } else if (valid && op == SetEnabled && length == 33 && payload[32] <= 1) {
    Id target{};
    memcpy(target.data(), payload, target.size());
    result = registry.setEnabled(actor, request, expected, target, payload[32] == 1);
  } else if (valid && op == SetLegacy) {
    result = registry.setLegacy(actor, request, expected, payload[0] == 1, configured);
  } else if (valid && op == Delete && length == 32) {
    Id target{};
    memcpy(target.data(), payload, target.size());
    result = registry.revoke(actor, request, expected, target);
  }
  // Malformed frames never convey authority. A duplicate mutation can carry
  // an older receipt revision, but the flags always describe current access.
  role = valid && result.status != Status::Invalid ? registry.role(actor) : Role::None;
  if (role == Role::None) result.revision = 0;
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
}  // namespace access_v2
