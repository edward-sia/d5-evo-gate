#include "access_registry.h"
#include "domain/movement.h"

#include <new>

namespace access_v2 {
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
  return ready_ && canRotate(state_);
}

bool Registry::legacyActive(bool configured) const {
  return canSetLegacy(configured) && state_.legacy == Legacy::Grace;
}

bool Registry::canSetLegacy(bool configured) const {
  return configured && ready_ && allowsLegacyChange(state_);
}

Role Registry::role(const Id& id) const {
  return ready_ ? roleOf(state_, id) : Role::None;
}

bool Registry::isRevoked(const Id& id) const {
  return ready_ && contains(state_.revoked, state_.revokedCount, id);
}

Result Registry::provision(const Id& gateId, const Device& verifiedOwner,
                           const Id& recoveryVerifier, Legacy legacy) {
  if (!blank_ || gateId != state_.gateId) return {Status::Denied, 0};
  if (!validProvision(verifiedOwner, recoveryVerifier, legacy)) return {Status::Invalid, 0};
  blank_ = false;
  if (!store_.pristine()) return {Status::Storage, 0};
  initializeOwner(state_, verifiedOwner, recoveryVerifier, legacy);
  if (!saveHistory(store_, state_.gateId, history_)) return {Status::Storage, 0};
  return persistAuthority();
}

Result Registry::persistAuthority() {
  ready_ = false;
  ready_ = saveRegistry(store_, state_);
  return ready_ ? Result{Status::Ok, state_.revision} : Result{Status::Storage, 0};
}

Result Registry::grant(const Id& actor, const RequestId& request, Revision expected, const Device& tenant) {
  return mutate(actor, request, expected, {Operation::Grant, &tenant});
}

Result Registry::setEnabled(const Id& actor, const RequestId& request, Revision expected,
                            const Id& target, bool enabled) {
  const auto action = enabled ? Operation::Enable : Operation::Disable;
  return mutate(actor, request, expected, {action, nullptr, &target});
}

Result Registry::revoke(const Id& actor, const RequestId& request, Revision expected, const Id& target) {
  return mutate(actor, request, expected, {Operation::Revoke, nullptr, &target});
}

Result Registry::setLegacy(const Id& actor, const RequestId& request, Revision expected,
                           bool enabled, bool configured) {
  if (!ready_) return {Status::Storage, 0};
  if (!configured) return {Status::Denied, role(actor) == Role::Owner ? state_.revision : 0};
  return mutate(actor, request, expected, {enabled ? Operation::LegacyOn : Operation::LegacyOff});
}

Result Registry::retireLegacy(const Id& actor, const RequestId& request, Revision expected) {
  return mutate(actor, request, expected, {Operation::Retire});
}

Result Registry::replaceOwner(const Id& actor, const RequestId& request, Revision expected,
                              const Device& verifiedNewOwner, const Id& newRecoveryVerifier) {
  return mutate(actor, request, expected, {Operation::Replace, &verifiedNewOwner, nullptr, &newRecoveryVerifier});
}

Result Registry::recover(const Id& oldRecoveryVerifier, const RequestId& request, Revision expected,
                         const Device& verifiedNewOwner, const Id& newRecoveryVerifier) {
  if (!ready_) return {Status::Storage, 0};
  if (!sameVerifier(oldRecoveryVerifier, state_.recoveryVerifier)) return {Status::Denied, 0};
  return mutate(state_.owner.id, request, expected,
                {Operation::Recover, &verifiedNewOwner, nullptr, &newRecoveryVerifier});
}

Result Registry::mutate(const Id& actor, const RequestId& request, Revision expected,
                        const MembershipChange& change) {
  if (!ready_) return {Status::Storage, 0};
  Receipt receipt;
  receipt.actor = actor;
  receipt.request = request;
  const Revision previous = state_.revision;
  const auto result = applyChange(state_, change, expected, receipt, receiptDigest);
  if (result.status == Status::Storage) ready_ = false;
  return previous == state_.revision ? result : persistAuthority();
}

uint64_t Registry::pedToken(const Id& actor) const {
  return ready_ ? nextToken(state_, history_, actor) : 0;
}

Result Registry::acceptPed(const Id& actor, const RequestId& request, uint64_t token) {
  if (!ready_) return {Status::Storage, 0};
  const Status status = reserveMovement(state_, history_, actor, request, token);
  if (status == Status::Denied) return {status, 0};
  if (status != Status::Ok) return {status, state_.revision};
  ready_ = false;
  ready_ = saveHistory(store_, state_.gateId, history_);
  return ready_ ? Result{Status::Ok, state_.revision} : Result{Status::Storage, 0};
}
}
