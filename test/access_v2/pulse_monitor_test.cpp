#include "pulse_monitor.h"
#include <cassert>
#include <cstdio>
using namespace access_v2;

int main() {
  PulseMonitor p;
  assert(p.sample(0, false, 0) == PulseMonitor::Quiet && p.idle());
  p.start(100);
  assert(!p.idle());
  assert(p.sample(120, true, 120) == PulseMonitor::Quiet);
  assert(p.sample(499900, true, 499900) == PulseMonitor::Quiet);
  assert(p.sample(500220, false, 500220) == PulseMonitor::Ended);
  assert(p.minimum() == 499780 && p.maximum() == 500120 && p.idle());
  assert(p.sample(600000, false, 600000) == PulseMonitor::Quiet);

  // Delayed first sample only establishes a wider interval.
  p.start(1000000);
  p.sample(1300000, true, 1300000);
  assert(p.sample(1510000, false, 1510000) == PulseMonitor::Inconclusive);
  assert(p.minimum() == 0 && p.maximum() == 510000);

  PulseMonitor delayed;
  delayed.start(100);
  delayed.sample(120, true, 220);
  delayed.sample(499900, true, 500000);
  assert(delayed.sample(500200, false, 500400) == PulseMonitor::Ended);
  assert(delayed.minimum() == 499680 && delayed.maximum() == 500300);
  PulseMonitor shortPulse;
  shortPulse.start(0);
  shortPulse.sample(100, true, 101);
  assert(shortPulse.sample(2000, false, 2001) == PulseMonitor::Fault && !shortPulse.idle());
  PulseMonitor longPulse;
  longPulse.start(0);
  longPulse.sample(100, true, 101);
  longPulse.sample(650000, true, 650001);
  assert(longPulse.sample(660000, false, 660001) == PulseMonitor::Fault && !longPulse.idle());
  PulseMonitor late;
  late.start(0);
  late.sample(100, true, 101);
  assert(late.sample(900000, false, 900001) == PulseMonitor::Inconclusive);
  PulseMonitor failed;
  failed.fail();
  assert(!failed.idle());
  PulseMonitor unexpected;
  assert(unexpected.sample(1, true, 1) == PulseMonitor::Fault);
  assert(unexpected.sample(2, false, 2) == PulseMonitor::Quiet && !unexpected.idle());
  PulseMonitor stuck;
  stuck.start(0);
  stuck.sample(100, true, 100);
  assert(stuck.sample(800000, true, 800000) == PulseMonitor::Fault);
  assert(!stuck.idle());
  PulseMonitor missed;
  missed.start(0);
  assert(missed.sample(800000, false, 800000) == PulseMonitor::Fault && !missed.idle());
  puts("GPIO timing bounds, missed pulse and latched fault tests passed");
}

