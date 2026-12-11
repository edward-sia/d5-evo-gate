#include <unity.h>

#include "devices.h"
#include "domain/device.h"

using namespace gate_access;
using testing::id;

void setUp() {}

void tearDown() {}

void test_create_keeps_every_field() {
  Device device;
  TEST_ASSERT_TRUE(Device::create(id(7), "Alice", "2B", device));
  TEST_ASSERT_TRUE(device.valid());
  TEST_ASSERT_TRUE(device.id() == id(7));
  TEST_ASSERT_EQUAL_STRING("Alice", device.label());
  TEST_ASSERT_EQUAL_STRING("2B", device.unit());
}

void test_create_rejects_bad_input_and_clears_the_output() {
  Device device = testing::device(7);
  TEST_ASSERT_FALSE(Device::create(DeviceId(), "Alice", "", device));
  TEST_ASSERT_FALSE(device.valid());
  TEST_ASSERT_FALSE(Device::create(id(7), "", "", device));
  TEST_ASSERT_FALSE(Device::create(id(7), "Alice", " 2B", device));
  TEST_ASSERT_FALSE(device.valid());
}

void test_default_device_is_invalid() { TEST_ASSERT_FALSE(Device().valid()); }

void test_equality_compares_every_field() {
  TEST_ASSERT_TRUE(testing::device(2, "Alice", "2B") == testing::device(2, "Alice", "2B"));
  TEST_ASSERT_TRUE(testing::device(2, "Alice", "2B") != testing::device(3, "Alice", "2B"));
  TEST_ASSERT_TRUE(testing::device(2, "Alice", "2B") != testing::device(2, "Bob", "2B"));
  TEST_ASSERT_TRUE(testing::device(2, "Alice", "2B") != testing::device(2, "Alice", "3C"));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_create_keeps_every_field);
  RUN_TEST(test_create_rejects_bad_input_and_clears_the_output);
  RUN_TEST(test_default_device_is_invalid);
  RUN_TEST(test_equality_compares_every_field);
  return UNITY_END();
}
