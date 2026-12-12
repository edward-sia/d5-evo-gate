#pragma once
#include "application/record_store.h"

namespace access_v2 {
class Registry {
 public:
  explicit Registry(Store& store) : store_(store) {}
  Registry(const Registry&) = delete;
  Registry& operator=(const Registry&) = delete;

  Status load(const Id& gateId);
  bool canProvision() const { return blank_; }
  const State* state() const { return ready_ ? &state_ : nullptr; }
  bool canRotateOwner() const;
  bool legacyActive(bool configured) const;
  bool canSetLegacy(bool configured) const;
  Role role(const Id& id) const;
  const Device* device(const Id& id) const;
  bool isRevoked(const Id& id) const;

  Result provision(const Id& gateId, const Device& verifiedOwner,
                   const Id& recoveryVerifier, Legacy legacy = Legacy::Disabled);
  Result replaceOwner(const Id& actor, const RequestId& request, Revision expected,
                      const Device& verifiedNewOwner, const Id& newRecoveryVerifier);
  Result recover(const Id& oldRecoveryVerifier, const RequestId& request, Revision expected,
                 const Device& verifiedNewOwner, const Id& newRecoveryVerifier);

  uint64_t pedToken(const Id& actor) const;
  Result acceptPed(const Id& actor, const RequestId& request, uint64_t token);

  Result grant(const Id& actor, const RequestId& request, Revision expected, const Device& tenant);
  Result setEnabled(const Id& actor, const RequestId& request, Revision expected, const Id& target, bool enabled);
  Result revoke(const Id& actor, const RequestId& request, Revision expected, const Id& target);
  Result setLegacy(const Id& actor, const RequestId& request, Revision expected, bool enabled, bool configured);
  Result retireLegacy(const Id& actor, const RequestId& request, Revision expected);

 private:
  enum class Operation : uint8_t { Grant = 1, Revoke, Retire, Replace, Recover, Enable, Disable,
                                   LegacyOn, LegacyOff };
  Result mutate(Operation op, const Id& actor, const RequestId& request, Revision expected,
                const Device* added, const Id* target, const Id* newVerifier);
  Result persist(bool movement = false);
  Store& store_;
  State state_{};
  PedHistory history_[kMaxTenants + 1]{};
  bool ready_ = false;
  bool blank_ = false;
};
}
