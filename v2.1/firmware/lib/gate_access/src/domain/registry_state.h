#pragma once

#include "domain/label.h"
#include <array>
#include <stddef.h>
#include <stdint.h>

namespace access_v2 {

using Id = std::array<uint8_t, 32>;
using RequestId = std::array<uint8_t, 16>;
using Revision = uint32_t;

constexpr size_t kMaxDer = 768;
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

struct Device {
  Id id{};
  uint16_t derSize = 0;
  uint8_t der[kMaxDer]{};
  char label[kMaxLabel + 1]{};
  char unit[kMaxUnit + 1]{};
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

using History = PedHistory[kMaxTenants + 1];

bool sameVerifier(const Id& left, const Id& right);
bool validDevice(const Device& device);
bool contains(const Id* list, size_t count, const Id& id);
const Device* findMember(const State& state, const Id& id);
const Device* findGeneration(const State& state, Revision generation);
}
