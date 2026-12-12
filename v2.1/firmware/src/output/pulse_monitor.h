#pragma once
#include <stdint.h>

namespace access_v2 {
class PulseMonitor {
 public:
  enum Event { Quiet, Ended, Inconclusive, Fault };

  bool idle() const { return !armed_ && !fault_; }
  Event fail() { fault_ = true; return Fault; }

  void start(int64_t now) {
    armed_ = true;
    seen_ = false;
    start_ = lastLowBefore_ = now;
  }

  Event sample(int64_t before, bool high, int64_t after) {
    if (fault_) return Quiet;
    if (!armed_) return high ? fail() : Quiet;
    if (high) {
      if (before - start_ >= timeoutUs) return fail();
      if (!seen_) firstHighAfter_ = after;
      seen_ = true;
      lastHighBefore_ = before;
    } else if (seen_) {
      firstLowAfter_ = after;
      armed_ = false;
      if (maximum() < minimumUs || minimum() > maximumUs) return fail();
      return minimum() >= minimumUs && maximum() <= maximumUs ? Ended : Inconclusive;
    } else {
      if (before - start_ >= timeoutUs) return fail();
      lastLowBefore_ = before;
    }
    return Quiet;
  }

  int64_t minimum() const {
    return lastHighBefore_ > firstHighAfter_ ? lastHighBefore_ - firstHighAfter_ : 0;
  }
  int64_t maximum() const { return firstLowAfter_ - lastLowBefore_; }

 private:
  static constexpr int64_t minimumUs = 450000;
  static constexpr int64_t maximumUs = 550000;
  static constexpr int64_t timeoutUs = 750000;

  bool armed_ = false, seen_ = false, fault_ = false;
  int64_t start_ = 0, lastLowBefore_ = 0, firstHighAfter_ = 0;
  int64_t lastHighBefore_ = 0, firstLowAfter_ = 0;
};
}
