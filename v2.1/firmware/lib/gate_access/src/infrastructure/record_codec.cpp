#include "infrastructure/record_codec.h"
#include <limits>

namespace access_v2 {
bool encode(Writer& w, const State& s) {
  if (!w.put(registryTag, 4) || !w.put(s.gateId) || !w.revision(s.revision) ||
      !w.byte(static_cast<uint8_t>(s.legacy)) || !w.put(s.recoveryVerifier) ||
      !w.member(s.owner) || !w.byte(s.tenantCount)) return false;
  for (size_t i = 0; i < s.tenantCount; ++i)
    if (!w.member(s.tenants[i])) return false;
  if (!w.byte(s.revokedCount)) return false;
  for (size_t i = 0; i < s.revokedCount; ++i)
    if (!w.put(s.revoked[i])) return false;
  if (!w.byte(s.receiptCount)) return false;
  for (size_t i = 0; i < s.receiptCount; ++i) {
    const Receipt& r = s.receipts[i];
    if (!w.put(r.actor) || !w.put(r.request) || !w.put(r.digest) || !w.revision(r.revision)) return false;
  }
  return true;
}

bool decode(Reader& r, State& s) {
  uint8_t legacy;
  if (!r.header(registryTag, s.gateId) || !r.revision(s.revision) || !s.revision ||
      !r.byte(legacy) || legacy > static_cast<uint8_t>(Legacy::Retired) ||
      !r.get(s.recoveryVerifier) || s.recoveryVerifier == Id{} ||
      !r.member(s.owner, s.revision) || !s.owner.enabled) return false;
  s.legacy = static_cast<Legacy>(legacy);
  uint8_t count;
  if (!r.byte(count) || count > kMaxTenants) return false;
  s.tenantCount = 0;
  while (s.tenantCount < count) {
    auto& tenant = s.tenants[s.tenantCount];
    if (!r.member(tenant, s.revision) || findMember(s, tenant.id) ||
        findGeneration(s, tenant.generation)) return false;
    ++s.tenantCount;
  }
  if (!r.byte(s.revokedCount) || s.revokedCount > kMaxRevoked) return false;
  for (size_t i = 0; i < s.revokedCount; ++i) {
    auto& id = s.revoked[i];
    if (!r.get(id) || id == Id{} || findMember(s, id) || contains(s.revoked, i, id)) return false;
  }
  if (!r.byte(s.receiptCount) || s.receiptCount > kMaxReceipts || s.receiptCount >= s.revision) return false;
  for (size_t i = 0; i < s.receiptCount; ++i) {
    Receipt& receipt = s.receipts[i];
    if (!r.get(receipt.actor) ||
        (receipt.actor != s.owner.id && !contains(s.revoked, s.revokedCount, receipt.actor)) ||
        !r.get(receipt.request) || receipt.request == RequestId{} ||
        !r.get(receipt.digest) || receipt.digest == Id{} ||
        !r.revision(receipt.revision) || receipt.revision != s.revision - i) return false;
    for (size_t j = 0; j < i; ++j)
      if (s.receipts[j].request == receipt.request) return false;
  }
  return r.left == 0;
}

bool encodeHistory(Writer& w, const Id& gate, const History& history) {
  if (!w.put(movementTag, 4) || !w.put(gate)) return false;
  for (const auto& entry : history) {
    if (!w.revision(entry.generation) || !w.revision(entry.consumed) || !w.put(entry.last)) return false;
  }
  return true;
}

bool decodeHistory(Reader& r, const State& s, History& history) {
  if (!r.header(movementTag, s.gateId)) return false;
  for (size_t i = 0; i <= kMaxTenants; ++i) {
    auto& entry = history[i];
    if (!r.revision(entry.generation) || !r.revision(entry.consumed) || !r.get(entry.last)) return false;
    if (!entry.generation) {
      if (entry.consumed || entry.last != RequestId{}) return false;
      continue;
    }
    if (entry.generation > s.revision || !entry.consumed ||
        entry.consumed == std::numeric_limits<uint32_t>::max() || entry.last == RequestId{}) return false;
    const Device* member = findGeneration(s, entry.generation);
    if (member && !member->enabled) return false;
    for (size_t j = 0; j < i; ++j)
      if (history[j].generation == entry.generation) return false;
  }
  return r.left == 0;
}
}
