#pragma once

#include "roster_store.h"

namespace gate_access {

// Saves the roster as one blob in its own NVS partition. NVS already writes
// each blob atomically and checks it with a CRC, so one copy is enough.
//
// If the partition cannot be opened, nothing is erased automatically. The
// registry stays Unavailable until local USB service calls erase().
class NvsRosterStore final : public RosterStore {
 public:
  // `partition` is the label of a data/nvs partition used only for the roster.
  explicit NvsRosterStore(const char* partition = "gate_access") : partition_(partition) {}

  StoreRead read(uint8_t* bytes, size_t capacity, size_t& size) override;
  bool write(const uint8_t* bytes, size_t size) override;
  bool erase() override;

 private:
  bool open();

  const char* partition_;
  bool opened_ = false;
};

}  // namespace gate_access
