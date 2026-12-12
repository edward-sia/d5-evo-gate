#include "application/record_store.h"
#include "infrastructure/record_codec.h"

#include <memory>
#include <new>
#ifdef ESP_PLATFORM
#include <psa/crypto.h>
#elif defined(__APPLE__)
#include <CommonCrypto/CommonDigest.h>
#else
#include <openssl/sha.h>
#endif

namespace access_v2 {

namespace {
bool hash(const uint8_t* bytes, size_t size, Id& out) {
#ifdef ESP_PLATFORM
  size_t written = 0;
  return psa_crypto_init() == PSA_SUCCESS &&
         psa_hash_compute(PSA_ALG_SHA_256, bytes, size, out.data(), out.size(), &written) == PSA_SUCCESS &&
         written == out.size();
#elif defined(__APPLE__)
  return CC_SHA256(bytes, static_cast<CC_LONG>(size), out.data()) != nullptr;
#else
  return SHA256(bytes, size, out.data()) != nullptr;
#endif
}

struct Records { Record primary, mirror, seal; };
constexpr Records authority{Record::Primary, Record::Mirror, Record::Seal};
constexpr Records movement{Record::PedPrimary, Record::PedMirror, Record::PedSeal};

bool readMatching(Store& store, Record key, uint8_t* bytes, size_t capacity, const Id& expected, size_t& size) {
  Id digest;
  return store.read(key, bytes, capacity, size) == Read::Found && size > 0 && size <= capacity &&
         hash(bytes, size, digest) && digest == expected;
}

bool readSealed(Store& store, Records keys, uint8_t* bytes, size_t capacity, size_t& size) {
  Id seal;
  return store.read(keys.seal, seal.data(), seal.size(), size) == Read::Found && size == seal.size() &&
         readMatching(store, keys.primary, bytes, capacity, seal, size) &&
         readMatching(store, keys.mirror, bytes, capacity, seal, size);
}

template<class Encode>
bool commit(Store& store, Records keys, size_t capacity, Encode encodeRecord) {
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
}

bool readRegistry(Store& store, State& state, History& history) {
  std::unique_ptr<uint8_t[]> bytes(new (std::nothrow) uint8_t[registryBytes]);
  if (!bytes) return false;
  size_t size;
  if (!readSealed(store, authority, bytes.get(), registryBytes, size)) return false;
  Reader stateReader{bytes.get(), size};
  if (!decode(stateReader, state)) return false;
  if (!readSealed(store, movement, bytes.get(), movementBytes, size)) return false;
  Reader historyReader{bytes.get(), size};
  if (!decodeHistory(historyReader, state, history)) return false;
  return true;
}

bool saveRegistry(Store& store, const State& state) {
  return commit(store, authority, registryBytes, [&](Writer& w) { return encode(w, state); });
}

bool saveHistory(Store& store, const Id& gate, const History& history) {
  return commit(store, movement, movementBytes, [&](Writer& w) { return encodeHistory(w, gate, history); });
}

bool receiptDigest(const Id& gate, const Id& actor, const RequestId& request, Revision revision,
                   uint8_t operation, const Device* added, const Id* target,
                   const Id* verifier, Id& digest) {
  uint8_t bytes[operationBytes];
  Writer w(bytes, sizeof(bytes));
  return w.put(registryTag, 4) && w.put(gate) && w.put(actor) && w.put(request) &&
         w.revision(revision) && w.byte(operation) && (!added || w.device(*added)) &&
         (!target || w.put(*target)) && (!verifier || w.put(*verifier)) &&
         hash(bytes, w.size, digest);
}
}
