#pragma once
#include <stdint.h>

namespace access_v2 {
class Cooldown {
 public:
  explicit Cooldown(uint32_t intervalMs) : intervalUs_(int64_t(intervalMs) * 1000) {}
  void restart(int64_t now) { nextAllowed_ = now + intervalUs_; }
  bool ready(int64_t now) const { return now >= nextAllowed_; }

 private:
  const int64_t intervalUs_;
  int64_t nextAllowed_ = 0;
};
}
