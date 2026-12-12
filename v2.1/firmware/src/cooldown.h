#pragma once
#include <stdint.h>
#include "app_config.h"

namespace access_v2 {
class Cooldown {
 public:
  void restart(int64_t now) { nextAllowed_ = now + AppConfig::kCooldownMs * 1000ULL; }
  bool ready(int64_t now) const { return now >= nextAllowed_; }

 private:
  int64_t nextAllowed_ = 0;
};
}
