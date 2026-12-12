#include "application/access_registry.h"

namespace gate_access {

AccessRegistry::State AccessRegistry::load() {
  roster_ = Roster();
  const LoadResult result = repository_.load(roster_);
  if (result == LoadResult::Found && roster_.provisioned()) {
    state_ = State::Ready;
  } else {
    roster_ = Roster();
    state_ = result == LoadResult::Missing ? State::Blank : State::Unavailable;
  }
  return state_;
}

Status AccessRegistry::provision(const Device& owner) {
  if (state_ == State::Unavailable) return Status::Storage;
  return commit(roster_.provision(owner));
}

Status AccessRegistry::grant(const DeviceId& actor, const Device& device) {
  if (state_ == State::Unavailable) return Status::Storage;
  return commit(roster_.grant(actor, device));
}

Status AccessRegistry::revoke(const DeviceId& actor, const DeviceId& target) {
  if (state_ == State::Unavailable) return Status::Storage;
  return commit(roster_.revoke(actor, target));
}

Status AccessRegistry::setEnabled(const DeviceId& actor, const DeviceId& target, bool enabled) {
  if (state_ == State::Unavailable) return Status::Storage;
  return commit(roster_.setEnabled(actor, target, enabled));
}

Status AccessRegistry::erase() {
  return repository_.erase() && load() == State::Blank ? Status::Ok : Status::Storage;
}

Status AccessRegistry::commit(Change change) {
  if (change.status != Status::Ok || !change.changed) return change.status;
  if (repository_.save(roster_)) {
    state_ = State::Ready;
    return Status::Ok;
  }
  load();
  return Status::Storage;
}

}  // namespace gate_access
