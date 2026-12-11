#pragma once

#include <stddef.h>
#include <stdint.h>

namespace gate_access {

enum class StoreRead { Found, Missing, Error };

// Where the encoded roster is saved. One record, written as a whole.
class RosterStore {
 public:
  virtual ~RosterStore() = default;

  // Missing means nothing was ever saved, or it was erased.
  // Error covers everything else, including a record larger than `capacity`.
  virtual StoreRead read(uint8_t* bytes, size_t capacity, size_t& size) = 0;

  // True only once the bytes are committed.
  virtual bool write(const uint8_t* bytes, size_t size) = 0;

  // Removes the saved roster, even if the storage could not be opened.
  virtual bool erase() = 0;
};

}  // namespace gate_access
