#include "access_registry.h"

#include <algorithm>
#include <cstring>
#include <limits>
#include <memory>
#include <new>
#ifdef ESP_PLATFORM
#include <psa/crypto.h>
#else
#include <openssl/sha.h>
#endif

namespace access_v2 {
namespace {

// Stable big-endian representation. Never persist compiler padding. Counts and
// lengths bound all reads before touching application state.
constexpr uint8_t registryTag[] = {'D','5','R',2};
constexpr uint8_t movementTag[] = {'D','5','P',2};
constexpr size_t encodedDevice = 32 + 2 + kMaxDer + 1 + kMaxLabel + 1 + kMaxUnit;
constexpr size_t registryBytes = 4 + 32 + 4 + 1 + 32 + 3 +
    (1 + kMaxTenants) * (encodedDevice + 1 + 4) + kMaxRevoked * 32 + kMaxReceipts * (32 + 16 + 32 + 4);
constexpr size_t movementBytes = 4 + 32 + (kMaxTenants + 1) * (4 + 4 + 16);
constexpr size_t operationBytes = 4 + 32 + 32 + 16 + 4 + 1 + encodedDevice + 32;
static_assert(registryBytes == 16749 && movementBytes == 444, "Review 64 KiB NVS budget");

bool hash(const uint8_t* bytes, size_t size, Id& out) {
#ifdef ESP_PLATFORM
  size_t written = 0;
  return psa_crypto_init() == PSA_SUCCESS &&
         psa_hash_compute(PSA_ALG_SHA_256, bytes, size, out.data(), out.size(), &written) == PSA_SUCCESS &&
         written == out.size();
#else
  return SHA256(bytes, size, out.data()) != nullptr;
#endif
}

bool sameVerifier(const Id& a, const Id& b) {
  volatile uint8_t difference = 0;
  for (size_t i = 0; i < a.size(); ++i) difference = uint8_t(difference | (a[i] ^ b[i]));
  return difference == 0;
}

template<size_t N>
bool validText(const char (&text)[N], bool required) {
  const auto* bytes = reinterpret_cast<const uint8_t*>(text);
  size_t i = 0;
  bool visible = false;
  while (i < N && bytes[i]) {
    uint32_t cp = bytes[i++];
    unsigned trailing = 0;
    uint32_t minimum = 0;
    if (cp >= 0xf0 && cp <= 0xf4) { cp &= 7; trailing = 3; minimum = 0x10000; }
    else if (cp >= 0xe0 && cp <= 0xef) { cp &= 15; trailing = 2; minimum = 0x800; }
    else if (cp >= 0xc2 && cp <= 0xdf) { cp &= 31; trailing = 1; minimum = 0x80; }
    else if (cp >= 0x80) return false;
    for (unsigned j = 0; j < trailing; ++j) {
      if (i >= N || (bytes[i] & 0xc0) != 0x80) return false;
      cp = (cp << 6) | (bytes[i++] & 63);
    }
    if (cp < minimum || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff) ||
        cp < 0x20 || (cp >= 0x7f && cp <= 0x9f) || cp == 0x061c ||
        cp == 0x200e || cp == 0x200f || (cp >= 0x202a && cp <= 0x202e) ||
        (cp >= 0x2066 && cp <= 0x2069)) return false;
    if (cp != ' ') visible = true;
  }
  return i < N && (!required || visible) && (!i || (text[0] != ' ' && text[i-1] != ' '));
}

bool validDevice(const Device& d) {
  return d.id != Id{} && d.derSize > 0 && d.derSize <= kMaxDer &&
         validText(d.label, true) && validText(d.unit, false);
}

struct Writer {
  uint8_t* bytes;
  size_t capacity;
  size_t size = 0;

  bool put(const void* data, size_t length) {
    if (length > capacity - size) return false;
    if (bytes) memcpy(bytes + size, data, length);
    size += length;
    return true;
  }
  template<size_t N> bool put(const std::array<uint8_t, N>& data) {
    return put(data.data(), N);
  }
  bool byte(uint8_t value) { return put(&value, 1); }
  bool revision(Revision value) {
    return byte(value >> 24) && byte(value >> 16) && byte(value >> 8) && byte(value);
  }
  bool text(const char* value) {
    const size_t length = strlen(value);
    return byte(length) && put(value, length);
  }
  bool device(const Device& d) {
    return validDevice(d) && put(d.id) && byte(d.derSize >> 8) && byte(d.derSize) &&
           put(d.der, d.derSize) && text(d.label) && text(d.unit);
  }
  bool member(const Device& d) {
    return device(d) && byte(d.enabled) && revision(d.generation);
  }
};

struct Reader {
  const uint8_t* bytes;
  size_t left;

  bool get(void* out, size_t size) {
    if (size > left) return false;
    memcpy(out, bytes, size);
    bytes += size;
    left -= size;
    return true;
  }
  template<size_t N> bool get(std::array<uint8_t, N>& value) {
    return get(value.data(), N);
  }
  bool byte(uint8_t& value) { return get(&value, 1); }
  bool revision(Revision& value) {
    uint8_t b[4];
    if (!get(b, sizeof(b))) return false;
    value = (uint32_t(b[0]) << 24) | (uint32_t(b[1]) << 16) | (uint32_t(b[2]) << 8) | b[3];
    return true;
  }
  template<size_t N> bool text(char (&value)[N]) {
    uint8_t length;
    if (!byte(length) || length >= N || !get(value, length) || memchr(value, 0, length)) return false;
    value[length] = 0;
    return true;
  }
  bool device(Device& d) {
    uint8_t high, low;
    if (!get(d.id) || !byte(high) || !byte(low)) return false;
    d.derSize = (uint16_t(high) << 8) | low;
    return d.derSize <= kMaxDer && get(d.der, d.derSize) && text(d.label) && text(d.unit) && validDevice(d);
  }
  bool member(Device& d, Revision current) {
    uint8_t enabled;
    if (!device(d) || !byte(enabled) || enabled > 1 ||
        !revision(d.generation) || !d.generation || d.generation > current) return false;
    d.enabled = enabled != 0;
    return true;
  }
  bool header(const uint8_t (&tag)[4], const Id& gate) {
    uint8_t actual[4];
    Id id;
    return get(actual, 4) && !memcmp(actual, tag, 4) && get(id) && id == gate;
  }
};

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

bool contains(const Id* list, size_t count, const Id& id) {
  return std::find(list, list + count, id) != list + count;
}

const Device* findMember(const State& s, const Id& id) {
  if (s.owner.id == id) return &s.owner;
  for (size_t i = 0; i < s.tenantCount; ++i)
    if (s.tenants[i].id == id) return &s.tenants[i];
  return nullptr;
}

// Generations are unique for the lifetime of this store. Retired generations
// can remain in the independently sealed PED ledger until their slot is reused.
const Device* findGeneration(const State& s, Revision generation) {
  if (s.owner.generation == generation) return &s.owner;
  for (size_t i = 0; i < s.tenantCount; ++i)
    if (s.tenants[i].generation == generation) return &s.tenants[i];
  return nullptr;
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
  // A migrated store starts above the previous revision with no old receipts.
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

using History = PedHistory[kMaxTenants + 1];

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

struct Records { Record primary, mirror, seal; };
constexpr Records authority{Record::Primary, Record::Mirror, Record::Seal};
constexpr Records movement{Record::PedPrimary, Record::PedMirror, Record::PedSeal};

bool readMatching(Store& store, Record key, uint8_t* bytes, size_t capacity, const Id& expected, size_t& size) {
  Id digest;
  return store.read(key, bytes, capacity, size) == Read::Found && size > 0 && size <= capacity &&
         hash(bytes, size, digest) && digest == expected;
}

// Boot accepts only matching copies with their independent commit seal.
// Never promote an older readable copy after a failed write or corruption.
bool readSealed(Store& store, Records keys, uint8_t* bytes, size_t capacity, size_t& size) {
  Id seal;
  return store.read(keys.seal, seal.data(), seal.size(), size) == Read::Found && size == seal.size() &&
         readMatching(store, keys.primary, bytes, capacity, seal, size) &&
         readMatching(store, keys.mirror, bytes, capacity, seal, size);
}

// Re-encode for each copy to reuse one bounded scratch buffer for readback.
template<class Encode>
bool commit(Store& store, Records keys, size_t capacity, Encode encodeRecord) {
  // Size the actual roster before allocating on a live TLS connection.
  Writer measure{nullptr, capacity};
  if (!encodeRecord(measure)) return false;
  capacity = measure.size;
  std::unique_ptr<uint8_t[]> buffer(new (std::nothrow) uint8_t[capacity]);
  if (!buffer) return false;
  Id seal{};
  for (Record key : {keys.primary, keys.mirror}) {
    Writer w{buffer.get(), capacity};
    Id digest;
    if (!encodeRecord(w) || !hash(buffer.get(), w.size, digest)) return false;
    if (key == keys.primary) seal = digest;
    if (digest != seal || !store.write(key, buffer.get(), w.size)) return false;
    size_t size = 0;
    if (!readMatching(store, key, buffer.get(), capacity, seal, size)) return false;
  }
  Id readback;
  size_t size = 0;
  return store.write(keys.seal, seal.data(), seal.size()) &&
         store.read(keys.seal, readback.data(), readback.size(), size) == Read::Found &&
         size == readback.size() && readback == seal &&
         readMatching(store, keys.primary, buffer.get(), capacity, seal, size) &&
         readMatching(store, keys.mirror, buffer.get(), capacity, seal, size);
}

template<class T>
void prepend(T* list, size_t count, const T& value) {
  std::move_backward(list, list + count - 1, list + count);
  list[0] = value;
}

}  // namespace

Status Registry::load(const Id& gateId) {
  // The input may alias the previously loaded state.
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
  std::unique_ptr<uint8_t[]> bytes(new (std::nothrow) uint8_t[registryBytes]);
  if (!bytes) return Status::Storage;
  size_t size;
  if (!readSealed(store_, authority, bytes.get(), registryBytes, size)) return Status::Storage;
  Reader stateReader{bytes.get(), size};
  if (!decode(stateReader, state_)) return Status::Storage;
  if (!readSealed(store_, movement, bytes.get(), movementBytes, size)) return Status::Storage;
  Reader historyReader{bytes.get(), size};
  if (!decodeHistory(historyReader, state_, history_)) return Status::Storage;
  ready_ = true;
  return Status::Ok;
}

const Device* Registry::device(const Id& id) const {
  return ready_ ? findMember(state_, id) : nullptr;
}

bool Registry::canRotateOwner() const {
  const Revision reserve = state_.legacy == Legacy::Grace ? 1 : 0;
  return ready_ && state_.revision < std::numeric_limits<Revision>::max() - reserve &&
         state_.revokedCount < kMaxRevoked;
}

bool Registry::legacyActive(bool configured) const {
  // An older store may already be exhausted with Grace saved. Fail closed.
  return canSetLegacy(configured) && state_.legacy == Legacy::Grace;
}

bool Registry::canSetLegacy(bool configured) const {
  return configured && ready_ && state_.legacy != Legacy::Retired &&
         state_.revision < std::numeric_limits<Revision>::max();
}

Role Registry::role(const Id& id) const {
  const Device* match = device(id);
  if (!match) return Role::None;
  if (match == &state_.owner) return Role::Owner;
  return match->enabled ? Role::Tenant : Role::Disabled;
}

bool Registry::isRevoked(const Id& id) const {
  return ready_ && contains(state_.revoked, state_.revokedCount, id);
}

Result Registry::provision(const Id& gateId, const Device& verifiedOwner,
                           const Id& recoveryVerifier, Legacy legacy) {
  if (!blank_ || gateId != state_.gateId) return {Status::Denied, 0};
  if (!validDevice(verifiedOwner) || recoveryVerifier == Id{} ||
      (legacy != Legacy::Disabled && legacy != Legacy::Grace)) return {Status::Invalid, 0};
  blank_ = false;
  if (!store_.pristine()) return {Status::Storage, 0};
  state_.owner = verifiedOwner;
  state_.owner.enabled = true;
  state_.owner.generation = 1;
  state_.revision = 1;
  state_.recoveryVerifier = recoveryVerifier;
  state_.legacy = legacy;
  // The authority seal is the last write. A partial first setup requires
  // local service, even if it only wrote the empty movement ledger.
  if (!commit(store_, movement, movementBytes, [this](Writer& w) {
        return encodeHistory(w, state_.gateId, history_);
      })) return {Status::Storage, 0};
  return persist();
}

Result Registry::persist(bool isMovement) {
  ready_ = false;
  const bool stored = isMovement
      ? commit(store_, movement, movementBytes, [this](Writer& w) {
          return encodeHistory(w, state_.gateId, history_);
        })
      : commit(store_, authority, registryBytes, [this](Writer& w) { return encode(w, state_); });
  if (!stored) return {Status::Storage, 0};
  ready_ = true;
  return {Status::Ok, state_.revision};
}

Result Registry::grant(const Id& actor, const RequestId& request, Revision expected, const Device& tenant) {
  return mutate(Operation::Grant, actor, request, expected, &tenant, nullptr, nullptr);
}

Result Registry::setEnabled(const Id& actor, const RequestId& request, Revision expected,
                            const Id& target, bool enabled) {
  return mutate(enabled ? Operation::Enable : Operation::Disable, actor, request, expected,
                nullptr, &target, nullptr);
}

Result Registry::revoke(const Id& actor, const RequestId& request, Revision expected, const Id& target) {
  return mutate(Operation::Revoke, actor, request, expected, nullptr, &target, nullptr);
}

Result Registry::setLegacy(const Id& actor, const RequestId& request, Revision expected,
                           bool enabled, bool configured) {
  if (!ready_) return {Status::Storage, 0};
  if (role(actor) != Role::Owner) return {Status::Denied, 0};
  // No historical receipt can bypass missing support or permanent retirement.
  if (!canSetLegacy(configured)) return {Status::Denied, state_.revision};
  return mutate(enabled ? Operation::LegacyOn : Operation::LegacyOff, actor, request, expected,
                nullptr, nullptr, nullptr);
}

Result Registry::retireLegacy(const Id& actor, const RequestId& request, Revision expected) {
  return mutate(Operation::Retire, actor, request, expected, nullptr, nullptr, nullptr);
}

Result Registry::replaceOwner(const Id& actor, const RequestId& request, Revision expected,
                              const Device& verifiedNewOwner, const Id& newRecoveryVerifier) {
  return mutate(Operation::Replace, actor, request, expected, &verifiedNewOwner, nullptr, &newRecoveryVerifier);
}

Result Registry::recover(const Id& oldRecoveryVerifier, const RequestId& request, Revision expected,
                         const Device& verifiedNewOwner, const Id& newRecoveryVerifier) {
  if (!ready_) return {Status::Storage, 0};
  if (!sameVerifier(oldRecoveryVerifier, state_.recoveryVerifier)) return {Status::Denied, 0};
  return mutate(Operation::Recover, state_.owner.id, request, expected, &verifiedNewOwner, nullptr, &newRecoveryVerifier);
}

Result Registry::mutate(Operation op, const Id& actor, const RequestId& request, Revision expected,
                        const Device* added, const Id* target, const Id* newVerifier) {
  if (!ready_) return {Status::Storage, 0};
  if (role(actor) != Role::Owner) return {Status::Denied, 0};
  const Revision current = state_.revision;
  if (request == RequestId{} || (added && !validDevice(*added)) || (target && *target == Id{}))
    return {Status::Invalid, current};

  // Bind durable retry receipts to the exact authenticated operation.
  uint8_t bytes[operationBytes];
  Writer w{bytes, sizeof(bytes)};
  Receipt receipt;
  receipt.actor = actor;
  receipt.request = request;
  if (!w.put(registryTag, 4) || !w.put(state_.gateId) || !w.put(actor) || !w.put(request) ||
      !w.revision(expected) || !w.byte(static_cast<uint8_t>(op)) || (added && !w.device(*added)) ||
      (target && !w.put(*target)) || (newVerifier && !w.put(*newVerifier)) ||
      !hash(bytes, w.size, receipt.digest)) {
    ready_ = false;
    return {Status::Storage, 0};
  }
  for (size_t i = 0; i < state_.receiptCount; ++i) {
    const Receipt& prior = state_.receipts[i];
    if (prior.request == request) {
      if (prior.actor == actor && prior.digest == receipt.digest) return {Status::Ok, prior.revision};
      return {Status::Conflict, current};
    }
  }
  if (expected != current) return {Status::Stale, current};
  if ((op == Operation::LegacyOn && state_.legacy == Legacy::Grace) ||
      (op == Operation::LegacyOff && state_.legacy == Legacy::Disabled))
    return {Status::Ok, current};
  size_t index = 0;
  if (target) {
    while (index < state_.tenantCount && state_.tenants[index].id != *target) ++index;
    if (index == state_.tenantCount) return {Status::Invalid, current};
    if ((op == Operation::Enable || op == Operation::Disable) &&
        state_.tenants[index].enabled == (op == Operation::Enable))
      return {Status::Ok, current};
  }
  // Never spend the last revision while leaving shared access on.
  const bool graceAfter = op == Operation::LegacyOn ||
      (state_.legacy == Legacy::Grace && op != Operation::LegacyOff && op != Operation::Retire);
  if (current == std::numeric_limits<Revision>::max() ||
      (graceAfter && current == std::numeric_limits<Revision>::max() - 1))
    return {Status::Full, current};
  if (added) {
    if (isRevoked(added->id)) return {Status::Revoked, current};
    if (device(added->id)) return {Status::Conflict, current};
    if (op != Operation::Grant && !canRotateOwner()) return {Status::Full, current};
    // Reserve the final retirement slot for lost-owner recovery.
    if (op == Operation::Replace && state_.revokedCount == kMaxRevoked - 1) return {Status::Full, current};
  }

  switch (op) {
    case Operation::Grant: {
      if (state_.tenantCount == kMaxTenants) return {Status::Full, current};
      Device& tenant = state_.tenants[state_.tenantCount++];
      tenant = *added;
      tenant.enabled = true;
      tenant.generation = current + 1;
      break;
    }
    case Operation::Enable:
    case Operation::Disable:
      state_.tenants[index].enabled = op == Operation::Enable;
      state_.tenants[index].generation = current + 1;
      break;
    case Operation::Revoke:
      --state_.tenantCount;
      for (; index < state_.tenantCount; ++index) state_.tenants[index] = state_.tenants[index + 1];
      state_.tenants[index] = Device{};
      break;
    case Operation::LegacyOn:
    case Operation::LegacyOff:
      state_.legacy = op == Operation::LegacyOn ? Legacy::Grace : Legacy::Disabled;
      break;
    case Operation::Retire:
      if (state_.legacy != Legacy::Grace) return {Status::Conflict, current};
      state_.legacy = Legacy::Retired;
      break;
    case Operation::Replace:
    case Operation::Recover:
      if (*newVerifier == Id{} || sameVerifier(*newVerifier, state_.recoveryVerifier))
        return {Status::Invalid, current};
      state_.revoked[state_.revokedCount++] = state_.owner.id;
      state_.owner = *added;
      state_.owner.enabled = true;
      state_.owner.generation = current + 1;
      state_.recoveryVerifier = *newVerifier;
      break;
  }
  receipt.revision = ++state_.revision;
  if (state_.receiptCount < kMaxReceipts) ++state_.receiptCount;
  prepend(state_.receipts, state_.receiptCount, receipt);
  return persist();
}

uint64_t Registry::pedToken(const Id& actor) const {
  const Device* member = device(actor);
  if (!member || !member->enabled) return 0;
  uint32_t consumed = 0;
  for (const auto& entry : history_) {
    if (entry.generation == member->generation) {
      consumed = entry.consumed;
      break;
    }
  }
  if (consumed == std::numeric_limits<uint32_t>::max()) return 0;
  return (uint64_t(member->generation) << 32) | (consumed + 1);
}

Result Registry::acceptPed(const Id& actor, const RequestId& request, uint64_t token) {
  if (!ready_) return {Status::Storage, 0};
  const Device* member = device(actor);
  if (!member || !member->enabled) return {Status::Denied, 0};
  if (request == RequestId{}) return {Status::Invalid, state_.revision};
  const uint64_t expected = pedToken(actor);
  if (!expected || uint32_t(expected) == std::numeric_limits<uint32_t>::max())
    return {Status::Full, state_.revision};
  if (token != expected) return {Status::Conflict, state_.revision};

  // New grants and state changes get a new generation at authority commit.
  // That single commit makes old ledger entries inert even after a reboot.
  PedHistory* selected = nullptr;
  for (auto& entry : history_) {
    if (entry.generation == member->generation) {
      if (entry.last == request) return {Status::Conflict, state_.revision};
      selected = &entry;
      break;
    }
    if (!selected && !findGeneration(state_, entry.generation)) selected = &entry;
  }
  if (!selected) return {Status::Full, state_.revision};
  *selected = PedHistory{member->generation, uint32_t(token), request};
  return persist(true);
}

}  // namespace access_v2
