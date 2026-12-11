#pragma once

#include "roster.h"
#include "roster_store.h"

namespace gate_access {

// Keeps the roster in memory equal to the saved copy.
//
// Each change is applied in memory, then saved. If the save fails, the saved
// copy is loaded again. If that also fails, the registry becomes Unavailable
// and every device has no role until a later load() succeeds.
//
// Call it from one task only. It holds a Roster, so keep it in static storage.
class AccessRegistry {
 public:
  enum class State {
    Unavailable,  // Storage failed or held a damaged roster. Nobody has access.
    Blank,        // Nothing saved yet. Waiting for Owner setup.
    Ready,
  };

  explicit AccessRegistry(RosterStore& store) : store_(store) {}
  AccessRegistry(const AccessRegistry&) = delete;
  AccessRegistry& operator=(const AccessRegistry&) = delete;

  State load();
  State state() const { return state_; }

  // Empty unless the state is Ready.
  const Roster& roster() const { return roster_; }

  Role role(const DeviceId& id) const;
  bool mayOpenPedestrian(const DeviceId& id) const;

  // Only while Blank. Owner setup is a local USB step.
  Status provision(const Device& owner);

  Status grant(const DeviceId& actor, const Device& device);
  Status revoke(const DeviceId& actor, const DeviceId& target);
  Status setEnabled(const DeviceId& actor, const DeviceId& target, bool enabled);

  // Local USB service only. Afterwards the gate waits for a new Owner.
  Status erase();

 private:
  Status persist(Roster::Change change);
  bool save();

  RosterStore& store_;
  Roster roster_;
  State state_ = State::Unavailable;
};

}  // namespace gate_access
