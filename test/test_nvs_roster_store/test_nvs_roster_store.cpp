#include <unity.h>

#include "fake_nvs.h"
#include "nvs_roster_store.h"

using namespace gate_access;

namespace {

const uint8_t kRecord[] = {'N', 'H', 'R', 1, 0, 0, 0, 1};

void assertRead(StoreRead expected, StoreRead actual) {
  TEST_ASSERT_EQUAL(static_cast<int>(expected), static_cast<int>(actual));
}

}  // namespace

void setUp() { fake_nvs::state = fake_nvs::State(); }

void tearDown() { TEST_ASSERT_EQUAL(0, fake_nvs::state.openHandles); }

void test_empty_partition_reads_missing() {
  NvsRosterStore store;
  uint8_t bytes[16];
  size_t size = 99;
  assertRead(StoreRead::Missing, store.read(bytes, sizeof(bytes), size));
  TEST_ASSERT_EQUAL(0, size);
}

void test_write_then_read_returns_the_same_bytes() {
  NvsRosterStore store;
  TEST_ASSERT_TRUE(store.write(kRecord, sizeof(kRecord)));
  uint8_t bytes[16] = {};
  size_t size = 0;
  assertRead(StoreRead::Found, store.read(bytes, sizeof(bytes), size));
  TEST_ASSERT_EQUAL(sizeof(kRecord), size);
  TEST_ASSERT_EQUAL_UINT8_ARRAY(kRecord, bytes, sizeof(kRecord));
}

void test_record_larger_than_the_buffer_is_an_error() {
  NvsRosterStore store;
  store.write(kRecord, sizeof(kRecord));
  uint8_t bytes[4];
  size_t size = 0;
  assertRead(StoreRead::Error, store.read(bytes, sizeof(bytes), size));
}

void test_failed_commit_keeps_the_previous_record() {
  NvsRosterStore store;
  store.write(kRecord, sizeof(kRecord));
  fake_nvs::state.failCommit = true;
  const uint8_t other[] = {9, 9};
  TEST_ASSERT_FALSE(store.write(other, sizeof(other)));
  uint8_t bytes[16];
  size_t size = 0;
  assertRead(StoreRead::Found, store.read(bytes, sizeof(bytes), size));
  TEST_ASSERT_EQUAL(sizeof(kRecord), size);
}

void test_missing_partition_is_an_error() {
  NvsRosterStore store("other");
  uint8_t bytes[16];
  size_t size = 0;
  assertRead(StoreRead::Error, store.read(bytes, sizeof(bytes), size));
  TEST_ASSERT_FALSE(store.write(kRecord, sizeof(kRecord)));
}

void test_damaged_partition_is_never_erased_automatically() {
  fake_nvs::state.initResult = ESP_ERR_NVS_NO_FREE_PAGES;
  NvsRosterStore store;
  uint8_t bytes[16];
  size_t size = 0;
  assertRead(StoreRead::Error, store.read(bytes, sizeof(bytes), size));
  TEST_ASSERT_FALSE(store.write(kRecord, sizeof(kRecord)));
  TEST_ASSERT_EQUAL(0, fake_nvs::state.erases);
}

void test_erase_recovers_a_damaged_partition() {
  fake_nvs::state.initResult = ESP_ERR_NVS_NO_FREE_PAGES;
  NvsRosterStore store;
  TEST_ASSERT_TRUE(store.erase());
  uint8_t bytes[16];
  size_t size = 0;
  assertRead(StoreRead::Missing, store.read(bytes, sizeof(bytes), size));
  TEST_ASSERT_TRUE(store.write(kRecord, sizeof(kRecord)));
}

void test_erase_removes_the_record() {
  NvsRosterStore store;
  store.write(kRecord, sizeof(kRecord));
  TEST_ASSERT_TRUE(store.erase());
  uint8_t bytes[16];
  size_t size = 0;
  assertRead(StoreRead::Missing, store.read(bytes, sizeof(bytes), size));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_empty_partition_reads_missing);
  RUN_TEST(test_write_then_read_returns_the_same_bytes);
  RUN_TEST(test_record_larger_than_the_buffer_is_an_error);
  RUN_TEST(test_failed_commit_keeps_the_previous_record);
  RUN_TEST(test_missing_partition_is_an_error);
  RUN_TEST(test_damaged_partition_is_never_erased_automatically);
  RUN_TEST(test_erase_recovers_a_damaged_partition);
  RUN_TEST(test_erase_removes_the_record);
  return UNITY_END();
}
