#pragma once

namespace access_v2 {
struct Output {
  virtual ~Output() = default;
  virtual bool legacyConfigured() const { return false; }
  virtual bool ready() = 0;
  virtual bool pulse() = 0;
};
}
