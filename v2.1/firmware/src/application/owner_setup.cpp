#include "owner_setup.h"
#include <domain/registry_state.h>

namespace access_v2 {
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
}
