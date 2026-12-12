#include "domain/membership.h"

#include <algorithm>
#include <limits>

namespace access_v2 {
namespace {
bool outOfRevisions(const State& state, bool keepGrace) {
  const Revision reserve = keepGrace ? 1 : 0;
  return state.revision >= std::numeric_limits<Revision>::max() - reserve;
}

void remember(State& state, Receipt receipt) {
  receipt.revision = ++state.revision;
  if (state.receiptCount < kMaxReceipts) ++state.receiptCount;
  auto* end = state.receipts + state.receiptCount;
  std::move_backward(state.receipts, end - 1, end);
  state.receipts[0] = receipt;
}

void activate(Device& slot, const Device& device, Revision generation) {
  slot = device;
  slot.enabled = true;
  slot.generation = generation;
}

Status addMember(State& state, const MembershipChange& change) {
  const Device& device = *change.added;
  if (contains(state.revoked, state.revokedCount, device.id)) return Status::Revoked;
  if (findMember(state, device.id)) return Status::Conflict;

  if (change.operation == Operation::Grant) {
    if (state.tenantCount == kMaxTenants) return Status::Full;
    activate(state.tenants[state.tenantCount++], device, state.revision + 1);
    return Status::Ok;
  }

  if (!canRotate(state)) return Status::Full;
  if (change.operation == Operation::Replace && state.revokedCount == kMaxRevoked - 1)
    return Status::Full;
  if (*change.verifier == Id{} || sameVerifier(*change.verifier, state.recoveryVerifier))
    return Status::Invalid;
  state.revoked[state.revokedCount++] = state.owner.id;
  activate(state.owner, device, state.revision + 1);
  state.recoveryVerifier = *change.verifier;
  return Status::Ok;
}

Status updateRoster(State& state, const MembershipChange& change, size_t index) {
  switch (change.operation) {
    case Operation::Grant:
    case Operation::Replace:
    case Operation::Recover:
      return addMember(state, change);
    case Operation::Enable:
    case Operation::Disable:
      state.tenants[index].enabled = change.operation == Operation::Enable;
      state.tenants[index].generation = state.revision + 1;
      break;
    case Operation::Revoke:
      --state.tenantCount;
      for (; index < state.tenantCount; ++index) state.tenants[index] = state.tenants[index + 1];
      state.tenants[index] = Device{};
      break;
    case Operation::LegacyOn:
      state.legacy = Legacy::Grace;
      break;
    case Operation::LegacyOff:
      state.legacy = Legacy::Disabled;
      break;
    case Operation::Retire:
      if (state.legacy != Legacy::Grace) return Status::Conflict;
      state.legacy = Legacy::Retired;
      break;
  }
  return Status::Ok;
}
}

bool MembershipChange::valid() const {
  switch (operation) {
    case Operation::Grant:
      return added && validDevice(*added) && !target && !verifier;
    case Operation::Replace:
    case Operation::Recover:
      return added && validDevice(*added) && !target && verifier;
    case Operation::Enable:
    case Operation::Disable:
    case Operation::Revoke:
      return target && *target != Id{} && !added && !verifier;
    case Operation::LegacyOn:
    case Operation::LegacyOff:
    case Operation::Retire:
      return !added && !target && !verifier;
  }
  return false;
}

Role roleOf(const State& state, const Id& actor) {
  if (!state.revision || actor == Id{}) return Role::None;
  const Device* member = findMember(state, actor);
  if (!member) return Role::None;
  if (member == &state.owner) return Role::Owner;
  return member->enabled ? Role::Tenant : Role::Disabled;
}

bool canRotate(const State& state) {
  return !outOfRevisions(state, state.legacy == Legacy::Grace) && state.revokedCount < kMaxRevoked;
}

bool allowsLegacyChange(const State& state) {
  return state.legacy != Legacy::Retired && !outOfRevisions(state, false);
}

bool validProvision(const Device& owner, const Id& verifier, Legacy legacy) {
  return validDevice(owner) && verifier != Id{} &&
         (legacy == Legacy::Disabled || legacy == Legacy::Grace);
}

void initializeOwner(State& state, const Device& owner, const Id& verifier, Legacy legacy) {
  state.revision = 1;
  activate(state.owner, owner, state.revision);
  state.recoveryVerifier = verifier;
  state.legacy = legacy;
}

Result applyChange(State& state, const MembershipChange& change, Revision expected,
                   Receipt receipt, ReceiptDigest& identify) {
  const Revision current = state.revision;
  if (roleOf(state, receipt.actor) != Role::Owner) return {Status::Denied, 0};
  const auto op = change.operation;
  if ((op == Operation::LegacyOn || op == Operation::LegacyOff) && !allowsLegacyChange(state))
    return {Status::Denied, current};
  if (receipt.request == RequestId{} || !change.valid()) return {Status::Invalid, current};
  if (!identify(state.gateId, expected, change, receipt)) return {Status::Storage, 0};

  for (size_t i = 0; i < state.receiptCount; ++i) {
    const Receipt& prior = state.receipts[i];
    if (prior.request != receipt.request) continue;
    if (prior.actor == receipt.actor && prior.digest == receipt.digest) return {Status::Ok, prior.revision};
    return {Status::Conflict, current};
  }
  if (expected != current) return {Status::Stale, current};

  if ((op == Operation::LegacyOn && state.legacy == Legacy::Grace) ||
      (op == Operation::LegacyOff && state.legacy == Legacy::Disabled))
    return {Status::Ok, current};
  size_t index = 0;
  if (change.target) {
    while (index < state.tenantCount && state.tenants[index].id != *change.target) ++index;
    if (index == state.tenantCount) return {Status::Invalid, current};
    if ((op == Operation::Enable || op == Operation::Disable) &&
        state.tenants[index].enabled == (op == Operation::Enable))
      return {Status::Ok, current};
  }

  const bool keepGrace = op == Operation::LegacyOn ||
      (state.legacy == Legacy::Grace && op != Operation::LegacyOff && op != Operation::Retire);
  if (outOfRevisions(state, keepGrace)) return {Status::Full, current};
  const Status status = updateRoster(state, change, index);
  if (status == Status::Ok) remember(state, receipt);
  return {status, state.revision};
}
}
