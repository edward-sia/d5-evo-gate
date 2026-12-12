#include "wire_codec.h"

namespace access_v2 {
using namespace wire;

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
  role = valid && result.status != Status::Invalid ? registry.role(actor) : Role::None;
  if (role == Role::None) result.revision = 0;
  return encodeReply(response, op, request, result, role, written, registry, actor, configured);
}
}
