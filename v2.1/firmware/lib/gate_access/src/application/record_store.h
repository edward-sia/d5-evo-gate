#pragma once
#include "domain/registry_state.h"

namespace access_v2 {
enum class Record { Primary, Mirror, Seal, PedPrimary, PedMirror, PedSeal };
enum class Read { Found, Missing, Error };

class Store {
 public:
  virtual ~Store() = default;
  virtual bool pristine() = 0;
  virtual Read read(Record record, uint8_t* data, size_t capacity, size_t& size) = 0;
  virtual bool write(Record record, const uint8_t* data, size_t size) = 0;
};

bool readRegistry(Store& store, State& state, History& history);
bool saveRegistry(Store& store, const State& state);
bool saveHistory(Store& store, const Id& gate, const History& history);
bool receiptDigest(const Id& gate, const Id& actor, const RequestId& request, Revision revision,
                   uint8_t operation, const Device* added, const Id* target,
                   const Id* verifier, Id& digest);
}
