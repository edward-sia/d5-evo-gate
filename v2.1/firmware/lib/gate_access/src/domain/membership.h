#pragma once

#include "domain/registry_state.h"

namespace access_v2 {
enum class Operation : uint8_t {
  Grant = 1, Revoke = 2, Retire = 3, Replace = 4, Recover = 5,
  Enable = 6, Disable = 7, LegacyOn = 8, LegacyOff = 9
};

struct MembershipChange {
  const Operation operation;
  const Device* const added;
  const Id* const target;
  const Id* const verifier;

  MembershipChange(Operation action, const Device* device = nullptr,
                   const Id* targetId = nullptr, const Id* newVerifier = nullptr)
      : operation(action), added(device), target(targetId), verifier(newVerifier) {}

  bool valid() const;
};

Role roleOf(const State& state, const Id& actor);
bool canRotate(const State& state);
bool allowsLegacyChange(const State& state);
bool validProvision(const Device& owner, const Id& verifier, Legacy legacy);
void initializeOwner(State& state, const Device& owner, const Id& verifier, Legacy legacy);
using ReceiptDigest = bool(const Id&, Revision, const MembershipChange&, Receipt&);
Result applyChange(State& state, const MembershipChange& change, Revision expected,
                   Receipt receipt, ReceiptDigest& identify);
}
