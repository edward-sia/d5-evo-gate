#include <access_registry.h>

#include <algorithm>
#include <limits>
#include <new>

namespace access_v2 {

namespace {
bool sameVerifier(const Id& a, const Id& b) {
  volatile uint8_t difference = 0;
  for (size_t i = 0; i < a.size(); ++i) difference = uint8_t(difference | (a[i] ^ b[i]));
  return difference == 0;
}

template<class T>
void prepend(T* list, size_t count, const T& value) {
  std::move_backward(list, list + count - 1, list + count);
  list[0] = value;
}
}

Status Registry::load(const Id& gateId) {
  Id gate = gateId;
  ready_ = blank_ = false;
  state_.~State();
  new (&state_) State{};
  state_.gateId = gate;
  for (auto& entry : history_) entry = PedHistory{};
  if (gate == Id{}) return Status::Storage;
  if (store_.pristine()) {
    blank_ = true;
    return Status::Storage;
  }
  ready_ = readRegistry(store_, state_, history_);
  return ready_ ? Status::Ok : Status::Storage;
}

const Device* Registry::device(const Id& id) const {
  return ready_ ? findMember(state_, id) : nullptr;
}

bool Registry::canRotateOwner() const {
  const Revision reserve = state_.legacy == Legacy::Grace ? 1 : 0;
  return ready_ && state_.revision < std::numeric_limits<Revision>::max() - reserve &&
         state_.revokedCount < kMaxRevoked;
}

bool Registry::legacyActive(bool configured) const {
  return canSetLegacy(configured) && state_.legacy == Legacy::Grace;
}

bool Registry::canSetLegacy(bool configured) const {
  return configured && ready_ && state_.legacy != Legacy::Retired &&
         state_.revision < std::numeric_limits<Revision>::max();
}

Role Registry::role(const Id& id) const {
  const Device* match = device(id);
  if (!match) return Role::None;
  if (match == &state_.owner) return Role::Owner;
  return match->enabled ? Role::Tenant : Role::Disabled;
}

bool Registry::isRevoked(const Id& id) const {
  return ready_ && contains(state_.revoked, state_.revokedCount, id);
}

Result Registry::provision(const Id& gateId, const Device& verifiedOwner,
                           const Id& recoveryVerifier, Legacy legacy) {
  if (!blank_ || gateId != state_.gateId) return {Status::Denied, 0};
  if (!validDevice(verifiedOwner) || recoveryVerifier == Id{} ||
      (legacy != Legacy::Disabled && legacy != Legacy::Grace)) return {Status::Invalid, 0};
  blank_ = false;
  if (!store_.pristine()) return {Status::Storage, 0};
  state_.owner = verifiedOwner;
  state_.owner.enabled = true;
  state_.owner.generation = 1;
  state_.revision = 1;
  state_.recoveryVerifier = recoveryVerifier;
  state_.legacy = legacy;
  if (!saveHistory(store_, state_.gateId, history_)) return {Status::Storage, 0};
  return persist();
}

Result Registry::persist(bool isMovement) {
  ready_ = false;
  const bool stored = isMovement ? saveHistory(store_, state_.gateId, history_)
                                 : saveRegistry(store_, state_);
  if (!stored) return {Status::Storage, 0};
  ready_ = true;
  return {Status::Ok, state_.revision};
}

Result Registry::grant(const Id& actor, const RequestId& request, Revision expected, const Device& tenant) {
  return mutate(Operation::Grant, actor, request, expected, &tenant, nullptr, nullptr);
}

Result Registry::setEnabled(const Id& actor, const RequestId& request, Revision expected,
                            const Id& target, bool enabled) {
  return mutate(enabled ? Operation::Enable : Operation::Disable, actor, request, expected,
                nullptr, &target, nullptr);
}

Result Registry::revoke(const Id& actor, const RequestId& request, Revision expected, const Id& target) {
  return mutate(Operation::Revoke, actor, request, expected, nullptr, &target, nullptr);
}

Result Registry::setLegacy(const Id& actor, const RequestId& request, Revision expected,
                           bool enabled, bool configured) {
  if (!ready_) return {Status::Storage, 0};
  if (role(actor) != Role::Owner) return {Status::Denied, 0};
  if (!canSetLegacy(configured)) return {Status::Denied, state_.revision};
  return mutate(enabled ? Operation::LegacyOn : Operation::LegacyOff, actor, request, expected,
                nullptr, nullptr, nullptr);
}

Result Registry::retireLegacy(const Id& actor, const RequestId& request, Revision expected) {
  return mutate(Operation::Retire, actor, request, expected, nullptr, nullptr, nullptr);
}

Result Registry::replaceOwner(const Id& actor, const RequestId& request, Revision expected,
                              const Device& verifiedNewOwner, const Id& newRecoveryVerifier) {
  return mutate(Operation::Replace, actor, request, expected, &verifiedNewOwner, nullptr, &newRecoveryVerifier);
}

Result Registry::recover(const Id& oldRecoveryVerifier, const RequestId& request, Revision expected,
                         const Device& verifiedNewOwner, const Id& newRecoveryVerifier) {
  if (!ready_) return {Status::Storage, 0};
  if (!sameVerifier(oldRecoveryVerifier, state_.recoveryVerifier)) return {Status::Denied, 0};
  return mutate(Operation::Recover, state_.owner.id, request, expected, &verifiedNewOwner, nullptr, &newRecoveryVerifier);
}

Result Registry::mutate(Operation op, const Id& actor, const RequestId& request, Revision expected,
                        const Device* added, const Id* target, const Id* newVerifier) {
  if (!ready_) return {Status::Storage, 0};
  if (role(actor) != Role::Owner) return {Status::Denied, 0};
  const Revision current = state_.revision;
  if (request == RequestId{} || (added && !validDevice(*added)) || (target && *target == Id{}))
    return {Status::Invalid, current};

  Receipt receipt;
  receipt.actor = actor;
  receipt.request = request;
  if (!receiptDigest(state_.gateId, actor, request, expected, static_cast<uint8_t>(op),
                     added, target, newVerifier, receipt.digest)) {
    ready_ = false;
    return {Status::Storage, 0};
  }
  for (size_t i = 0; i < state_.receiptCount; ++i) {
    const Receipt& prior = state_.receipts[i];
    if (prior.request == request) {
      if (prior.actor == actor && prior.digest == receipt.digest) return {Status::Ok, prior.revision};
      return {Status::Conflict, current};
    }
  }
  if (expected != current) return {Status::Stale, current};
  if ((op == Operation::LegacyOn && state_.legacy == Legacy::Grace) ||
      (op == Operation::LegacyOff && state_.legacy == Legacy::Disabled))
    return {Status::Ok, current};
  size_t index = 0;
  if (target) {
    while (index < state_.tenantCount && state_.tenants[index].id != *target) ++index;
    if (index == state_.tenantCount) return {Status::Invalid, current};
    if ((op == Operation::Enable || op == Operation::Disable) &&
        state_.tenants[index].enabled == (op == Operation::Enable))
      return {Status::Ok, current};
  }
  const bool graceAfter = op == Operation::LegacyOn ||
      (state_.legacy == Legacy::Grace && op != Operation::LegacyOff && op != Operation::Retire);
  if (current == std::numeric_limits<Revision>::max() ||
      (graceAfter && current == std::numeric_limits<Revision>::max() - 1))
    return {Status::Full, current};
  if (added) {
    if (isRevoked(added->id)) return {Status::Revoked, current};
    if (device(added->id)) return {Status::Conflict, current};
    if (op != Operation::Grant && !canRotateOwner()) return {Status::Full, current};
    if (op == Operation::Replace && state_.revokedCount == kMaxRevoked - 1) return {Status::Full, current};
  }

  switch (op) {
    case Operation::Grant: {
      if (state_.tenantCount == kMaxTenants) return {Status::Full, current};
      Device& tenant = state_.tenants[state_.tenantCount++];
      tenant = *added;
      tenant.enabled = true;
      tenant.generation = current + 1;
      break;
    }
    case Operation::Enable:
    case Operation::Disable:
      state_.tenants[index].enabled = op == Operation::Enable;
      state_.tenants[index].generation = current + 1;
      break;
    case Operation::Revoke:
      --state_.tenantCount;
      for (; index < state_.tenantCount; ++index) state_.tenants[index] = state_.tenants[index + 1];
      state_.tenants[index] = Device{};
      break;
    case Operation::LegacyOn:
    case Operation::LegacyOff:
      state_.legacy = op == Operation::LegacyOn ? Legacy::Grace : Legacy::Disabled;
      break;
    case Operation::Retire:
      if (state_.legacy != Legacy::Grace) return {Status::Conflict, current};
      state_.legacy = Legacy::Retired;
      break;
    case Operation::Replace:
    case Operation::Recover:
      if (*newVerifier == Id{} || sameVerifier(*newVerifier, state_.recoveryVerifier))
        return {Status::Invalid, current};
      state_.revoked[state_.revokedCount++] = state_.owner.id;
      state_.owner = *added;
      state_.owner.enabled = true;
      state_.owner.generation = current + 1;
      state_.recoveryVerifier = *newVerifier;
      break;
  }
  receipt.revision = ++state_.revision;
  if (state_.receiptCount < kMaxReceipts) ++state_.receiptCount;
  prepend(state_.receipts, state_.receiptCount, receipt);
  return persist();
}
}
