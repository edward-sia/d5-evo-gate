#include "output/pulse_monitor.h"
#include "output/cooldown.h"
#include <unity.h>
using namespace access_v2;

void setUp() {}
void tearDown() {}

void test_interval_bounds_and_latched_faults() {
  PulseMonitor p;
  TEST_ASSERT_TRUE(p.sample(0, false, 0) == PulseMonitor::Quiet && p.idle());
  p.start(100);
  TEST_ASSERT_TRUE(!p.idle());
  TEST_ASSERT_TRUE(p.sample(120, true, 120) == PulseMonitor::Quiet);
  TEST_ASSERT_TRUE(p.sample(499900, true, 499900) == PulseMonitor::Quiet);
  TEST_ASSERT_TRUE(p.sample(500220, false, 500220) == PulseMonitor::Ended);
  TEST_ASSERT_TRUE(p.minimum() == 499780 && p.maximum() == 500120 && p.idle());
  TEST_ASSERT_TRUE(p.sample(600000, false, 600000) == PulseMonitor::Quiet);

  p.start(1000000);
  p.sample(1300000, true, 1300000);
  TEST_ASSERT_TRUE(p.sample(1510000, false, 1510000) == PulseMonitor::Inconclusive);
  TEST_ASSERT_TRUE(p.minimum() == 0 && p.maximum() == 510000);

  PulseMonitor delayed;
  delayed.start(100);
  delayed.sample(120, true, 220);
  delayed.sample(499900, true, 500000);
  TEST_ASSERT_TRUE(delayed.sample(500200, false, 500400) == PulseMonitor::Ended);
  TEST_ASSERT_TRUE(delayed.minimum() == 499680 && delayed.maximum() == 500300);
  PulseMonitor shortPulse;
  shortPulse.start(0);
  shortPulse.sample(100, true, 101);
  TEST_ASSERT_TRUE(shortPulse.sample(2000, false, 2001) == PulseMonitor::Fault && !shortPulse.idle());
  PulseMonitor longPulse;
  longPulse.start(0);
  longPulse.sample(100, true, 101);
  longPulse.sample(650000, true, 650001);
  TEST_ASSERT_TRUE(longPulse.sample(660000, false, 660001) == PulseMonitor::Fault && !longPulse.idle());
  PulseMonitor late;
  late.start(0);
  late.sample(100, true, 101);
  TEST_ASSERT_TRUE(late.sample(900000, false, 900001) == PulseMonitor::Inconclusive);
  PulseMonitor failed;
  failed.fail();
  TEST_ASSERT_TRUE(!failed.idle());
  PulseMonitor unexpected;
  TEST_ASSERT_TRUE(unexpected.sample(1, true, 1) == PulseMonitor::Fault);
  TEST_ASSERT_TRUE(unexpected.sample(2, false, 2) == PulseMonitor::Quiet && !unexpected.idle());
  PulseMonitor stuck;
  stuck.start(0);
  stuck.sample(100, true, 100);
  TEST_ASSERT_TRUE(stuck.sample(800000, true, 800000) == PulseMonitor::Fault);
  TEST_ASSERT_TRUE(!stuck.idle());
  PulseMonitor missed;
  missed.start(0);
  TEST_ASSERT_TRUE(missed.sample(800000, false, 800000) == PulseMonitor::Fault && !missed.idle());
}

void test_inclusive_diagnostic_band() {
  for (int64_t duration = 450000; duration <= 550000; duration += 100000) {
    PulseMonitor monitor;
    monitor.start(0);
    monitor.sample(0, true, 0);
    monitor.sample(duration, true, duration);
    TEST_ASSERT_TRUE(monitor.sample(duration, false, duration) == PulseMonitor::Ended);
  }
  PulseMonitor missing;
  missing.start(0);
  TEST_ASSERT_TRUE(missing.sample(749999, false, 749999) == PulseMonitor::Quiet);
  TEST_ASSERT_TRUE(missing.sample(750000, false, 750000) == PulseMonitor::Fault);
  PulseMonitor stuck;
  stuck.start(0);
  TEST_ASSERT_TRUE(stuck.sample(749999, true, 749999) == PulseMonitor::Quiet);
  TEST_ASSERT_TRUE(stuck.sample(750000, true, 750000) == PulseMonitor::Fault);
}

void test_cooldown_restarts_after_reset_and_pulse() {
  Cooldown cooldown(5000);
  cooldown.restart(1);
  TEST_ASSERT_FALSE(cooldown.ready(5000000));
  TEST_ASSERT_TRUE(cooldown.ready(5000001));
  cooldown.restart(5000001);
  TEST_ASSERT_FALSE(cooldown.ready(10000000));
  cooldown.restart(10000000);
  TEST_ASSERT_FALSE(cooldown.ready(14999999));
  TEST_ASSERT_TRUE(cooldown.ready(15000000));
}

void test_custom_cooldown_uses_milliseconds_at_large_uptime() {
  const int64_t start = 5000000000LL;
  Cooldown cooldown(2500);
  cooldown.restart(start);
  TEST_ASSERT_FALSE(cooldown.ready(start + 2499999));
  TEST_ASSERT_TRUE(cooldown.ready(start + 2500000));
  cooldown.restart(start + 2500000);
  TEST_ASSERT_FALSE(cooldown.ready(start + 4999999));
  TEST_ASSERT_TRUE(cooldown.ready(start + 5000000));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_interval_bounds_and_latched_faults);
  RUN_TEST(test_inclusive_diagnostic_band);
  RUN_TEST(test_cooldown_restarts_after_reset_and_pulse);
  RUN_TEST(test_custom_cooldown_uses_milliseconds_at_large_uptime);
  return UNITY_END();
}
