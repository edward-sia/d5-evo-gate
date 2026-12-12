#pragma once

#include "application/roster_repository.h"
#include "infrastructure/roster_codec.h"

namespace gate_access {

class NvsRosterRepository final : public RosterRepository {
 public:
  LoadResult load(Roster& out) override;
  bool save(const Roster& roster) override;
  bool erase() override;

 private:
  bool open();

  bool opened_ = false;
  uint8_t buffer_[kMaxEncodedRosterBytes];
};

}  // namespace gate_access
