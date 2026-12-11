#pragma once

#include <stdint.h>

#include "application/roster_repository.h"

namespace gate_access {

class AccessRegistry {
 public:
  enum class State : uint8_t { Unavailable, Blank, Ready };

  explicit AccessRegistry(RosterRepository& repository) : repository_(repository) {}
  AccessRegistry(const AccessRegistry&) = delete;
  AccessRegistry& operator=(const AccessRegistry&) = delete;

  State load();
  State state() const { return state_; }
  const Roster& roster() const { return roster_; }

  Status provision(const Device& owner);
  Status grant(const DeviceId& actor, const Device& device);
  Status revoke(const DeviceId& actor, const DeviceId& target);
  Status setEnabled(const DeviceId& actor, const DeviceId& target, bool enabled);
  Status erase();

 private:
  Status commit(Change change);

  RosterRepository& repository_;
  Roster roster_;
  State state_ = State::Unavailable;
};

}  // namespace gate_access
