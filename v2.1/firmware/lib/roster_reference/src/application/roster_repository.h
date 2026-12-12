#pragma once

#include <stdint.h>

#include "domain/roster.h"

namespace gate_access {

enum class LoadResult : uint8_t { Found, Missing, Failed };

class RosterRepository {
 public:
  virtual ~RosterRepository() {}
  virtual LoadResult load(Roster& out) = 0;
  virtual bool save(const Roster& roster) = 0;
  virtual bool erase() = 0;
};

}  // namespace gate_access
