#pragma once

#include <array>
#include <stddef.h>
#include <stdint.h>

namespace access_v2 {

using Id = std::array<uint8_t, 32>;         // SHA-256 of canonical P-256 SPKI
using RequestId = std::array<uint8_t, 16>;
using Revision = uint32_t;

constexpr size_t kMaxDer = 768;
constexpr size_t kMaxLabel = 48;
constexpr size_t kMaxUnit = 24;
constexpr size_t kMaxTenants = 16;
constexpr size_t kMaxRevoked = 32;
constexpr size_t kMaxReceipts = 8;

enum class Status : uint8_t {
  Ok = 0, Denied = 1, Stale = 2, Invalid = 3, Full = 4,
  Revoked = 5, Busy = 6, Storage = 7, Conflict = 8
};
enum class Role : uint8_t { None = 0, Tenant = 1, Owner = 2, Disabled = 3 };
enum class Legacy : uint8_t { Disabled = 0, Grace = 1, Retired = 2 };

struct Result {
  Status status;
  Revision revision;
};

// The caller validates the self-issued certificate, derives id from its public
// key and proves possession during TLS or protected local owner provisioning.
struct Device {
  Id id{};
  uint16_t derSize = 0;
  uint8_t der[kMaxDer]{};
  char label[kMaxLabel + 1]{};
  char unit[kMaxUnit + 1]{};
  // Assigned by the registry, never taken from an enrollment request.
  bool enabled = false;
  Revision generation = 0;
};

struct Receipt {
  Id actor{};
  RequestId request{};
  Id digest{};
  Revision revision = 0;
};

struct State {
  Id gateId{};
  Revision revision = 0;
  Legacy legacy = Legacy::Disabled;
  Device owner{};
  Device tenants[kMaxTenants]{};
  uint8_t tenantCount = 0;
  // Retired owners only. Tenant deletion never consumes these slots.
  Id revoked[kMaxRevoked]{};
  uint8_t revokedCount = 0;
  Id recoveryVerifier{};
  Receipt receipts[kMaxReceipts]{};
  uint8_t receiptCount = 0;
};

struct PedHistory {
  Revision generation = 0;
  uint32_t consumed = 0;
  RequestId last{};
};

enum class Record { Primary, Mirror, Seal, PedPrimary, PedMirror, PedSeal };
enum class Read { Found, Missing, Error };

class Store {
 public:
  virtual ~Store() = default;
  // True only on a positively verified erased store.
  virtual bool pristine() = 0;
  virtual Read read(Record record, uint8_t* data, size_t capacity, size_t& size) = 0;
  virtual bool write(Record record, const uint8_t* data, size_t size) = 0;
};

// Single owner task. Serialize load, mutations, authorization and dispatch.
// Place this object in static storage. Pointers become stale on any mutation.
class Registry {
 public:
  explicit Registry(Store& store) : store_(store) {}
  Registry(const Registry&) = delete;
  Registry& operator=(const Registry&) = delete;

  // Ok = loaded. Storage = unavailable; canProvision distinguishes erased.
  Status load(const Id& gateId);
  bool canProvision() const { return blank_; }
  const State* state() const { return ready_ ? &state_ : nullptr; }
  bool canRotateOwner() const;
  // Evaluate this again before every shared request, including after recovery.
  bool legacyActive(bool configured) const;
  bool canSetLegacy(bool configured) const;
  Role role(const Id& id) const;
  const Device* device(const Id& id) const;
  bool isRevoked(const Id& id) const;

  // Local-only. The adapter proves owner possession and authenticates any
  // intentional legacy migration before calling these operations.
  Result provision(const Id& gateId, const Device& verifiedOwner,
                   const Id& recoveryVerifier, Legacy legacy = Legacy::Disabled);
  Result replaceOwner(const Id& actor, const RequestId& request, Revision expected,
                      const Device& verifiedNewOwner, const Id& newRecoveryVerifier);
  Result recover(const Id& oldRecoveryVerifier, const RequestId& request, Revision expected,
                 const Device& verifiedNewOwner, const Id& newRecoveryVerifier);

  // Reserve only when the dispatcher is ready. Only Ok permits a single pulse.
  // A lost reply or reset after acceptance consumes the request.
  uint64_t pedToken(const Id& actor) const;
  Result acceptPed(const Id& actor, const RequestId& request, uint64_t token);

  Result grant(const Id& actor, const RequestId& request, Revision expected, const Device& tenant);
  Result setEnabled(const Id& actor, const RequestId& request, Revision expected, const Id& target, bool enabled);
  Result revoke(const Id& actor, const RequestId& request, Revision expected, const Id& target);
  Result setLegacy(const Id& actor, const RequestId& request, Revision expected, bool enabled, bool configured);
  Result retireLegacy(const Id& actor, const RequestId& request, Revision expected);

 private:
  // Values are part of persisted receipt digests. Append new operations.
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

}  // namespace access_v2
