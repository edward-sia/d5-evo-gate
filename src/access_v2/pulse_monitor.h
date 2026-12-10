#pragma once
#include <stdint.h>

namespace access_v2 {
// Bound a single continuous high interval using samples on either side of
// each edge. The pad cannot establish contact position or exclude glitches.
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
      if (before - start_ >= 750000) return fail();
      if (!seen_) firstHighAfter_ = after;
      seen_ = true;
      lastHighBefore_ = before;
    } else if (seen_) {
      firstLowAfter_ = after;
      armed_ = false;
      // A broad interval may reflect a delayed loop. Only latch when the
      // samples rule out the entire diagnostic band around the 500 ms target.
      if (maximum() < 450000 || minimum() > 550000) return fail();
      return minimum() >= 450000 && maximum() <= 550000 ? Ended : Inconclusive;
    } else {
      if (before - start_ >= 750000) return fail();
      lastLowBefore_ = before;
    }
    return Quiet;
  }

  int64_t minimum() const {
    return lastHighBefore_ > firstHighAfter_ ? lastHighBefore_ - firstHighAfter_ : 0;
  }
  int64_t maximum() const { return firstLowAfter_ - lastLowBefore_; }

 private:
  bool armed_ = false, seen_ = false, fault_ = false;
  int64_t start_ = 0, lastLowBefore_ = 0, firstHighAfter_ = 0;
  int64_t lastHighBefore_ = 0, firstLowAfter_ = 0;
};
}

