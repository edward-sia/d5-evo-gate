#include "setup_line.h"

namespace access_v2 {
namespace {
bool sameVerifier(const Id& a, const Id& b) {
  volatile uint8_t difference = 0;
  for (size_t i = 0; i < a.size(); ++i) difference = difference | (a[i] ^ b[i]);
  return difference == 0;
}
}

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

bool stageSelection(char* line, Registry& registry, Setup& setup, const Id& expectedGate,
                    const RequestId& request, uint32_t now) {
  using namespace setup_line;
  char* rest = nullptr;
  const char* command = strtok_r(line, " ", &rest);
  if (!command) return false;
  const bool recover = strcmp(command, "RECOVER") == 0;
  if (!recover && strcmp(command, "SETUP") != 0) return false;
  Id gate{}, previous{}, next{};
  if (!decode(strtok_r(nullptr, " ", &rest), gate.data(), gate.size()) || gate != expectedGate) return false;
  if (recover && !verifier(strtok_r(nullptr, " ", &rest), previous)) return false;
  if (!verifier(strtok_r(nullptr, " ", &rest), next)) return false;
  const char* text = strtok_r(nullptr, " ", &rest);
  if (!text || strtok_r(nullptr, " ", &rest)) return false;
  size_t size = strlen(text) / 2;
  uint8_t der[kMaxDer];
  Device device{};
  if (!size || size > sizeof(der) || !decode(text, der, size) || !decodeDevice(der, size, device)) return false;
  strcpy(device.label, "Owner");
  return setup.stage(registry, device, next, recover ? &previous : nullptr, request, now);
}
}
