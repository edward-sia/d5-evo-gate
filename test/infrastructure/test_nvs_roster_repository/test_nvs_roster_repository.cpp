#include <unity.h>

#include "assert_enum.h"
#include "devices.h"
#include "fake_nvs.h"
#include "infrastructure/nvs_roster_repository.h"

using namespace gate_access;
using testing::device;
using testing::id;

namespace {

NvsRosterRepository repository;
Roster saved;
Roster loaded;

std::vector<uint8_t>& storedBlob() { return fake_nvs::state.committed["access"]["roster"]; }

}  // namespace

void setUp() {
  fake_nvs::state = fake_nvs::State();
  repository = NvsRosterRepository();
  saved = Roster();
  saved.provision(device(1, "Owner"));
  saved.grant(id(1), device(2, "Alice", "2B"));
}

void tearDown() {
  TEST_ASSERT_EQUAL(0, fake_nvs::state.openHandles);
}

void test_empty_partition_loads_missing() {
  TEST_ASSERT_ENUM(LoadResult::Missing, repository.load(loaded));
}

void test_save_then_load_returns_the_same_roster() {
  TEST_ASSERT_TRUE(repository.save(saved));
  TEST_ASSERT_ENUM(LoadResult::Found, repository.load(loaded));
  TEST_ASSERT_TRUE(loaded.owner() == saved.owner());
  TEST_ASSERT_EQUAL(1, loaded.tenantCount());
  TEST_ASSERT_TRUE(loaded.tenant(0).device == saved.tenant(0).device);
}

void test_refuses_to_save_a_blank_roster() {
  TEST_ASSERT_FALSE(repository.save(Roster()));
  TEST_ASSERT_ENUM(LoadResult::Missing, repository.load(loaded));
}

void test_damaged_record_fails_to_load() {
  repository.save(saved);
  storedBlob().back() ^= 0xff;
  TEST_ASSERT_ENUM(LoadResult::Failed, repository.load(loaded));
  TEST_ASSERT_FALSE(loaded.provisioned());
}

void test_oversized_record_fails_to_load() {
  repository.save(saved);
  storedBlob().resize(kMaxEncodedRosterBytes + 1);
  TEST_ASSERT_ENUM(LoadResult::Failed, repository.load(loaded));
}

void test_failed_commit_keeps_the_previous_roster() {
  repository.save(saved);
  fake_nvs::state.failCommit = true;
  Roster changed = saved;
  changed.revoke(id(1), id(2));
  TEST_ASSERT_FALSE(repository.save(changed));
  TEST_ASSERT_ENUM(LoadResult::Found, repository.load(loaded));
  TEST_ASSERT_EQUAL(1, loaded.tenantCount());
}

void test_missing_partition_fails() {
  fake_nvs::state.partition = "other";
  TEST_ASSERT_ENUM(LoadResult::Failed, repository.load(loaded));
  TEST_ASSERT_FALSE(repository.save(saved));
}

void test_damaged_partition_is_never_erased_automatically() {
  fake_nvs::state.initResult = ESP_ERR_NVS_NO_FREE_PAGES;
  TEST_ASSERT_ENUM(LoadResult::Failed, repository.load(loaded));
  TEST_ASSERT_FALSE(repository.save(saved));
  TEST_ASSERT_EQUAL(0, fake_nvs::state.erases);
}

void test_erase_recovers_a_damaged_partition() {
  fake_nvs::state.initResult = ESP_ERR_NVS_NO_FREE_PAGES;
  TEST_ASSERT_TRUE(repository.erase());
  TEST_ASSERT_ENUM(LoadResult::Missing, repository.load(loaded));
  TEST_ASSERT_TRUE(repository.save(saved));
}

void test_erase_removes_the_roster() {
  repository.save(saved);
  TEST_ASSERT_TRUE(repository.erase());
  TEST_ASSERT_ENUM(LoadResult::Missing, repository.load(loaded));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_empty_partition_loads_missing);
  RUN_TEST(test_save_then_load_returns_the_same_roster);
  RUN_TEST(test_refuses_to_save_a_blank_roster);
  RUN_TEST(test_damaged_record_fails_to_load);
  RUN_TEST(test_oversized_record_fails_to_load);
  RUN_TEST(test_failed_commit_keeps_the_previous_roster);
  RUN_TEST(test_missing_partition_fails);
  RUN_TEST(test_damaged_partition_is_never_erased_automatically);
  RUN_TEST(test_erase_recovers_a_damaged_partition);
  RUN_TEST(test_erase_removes_the_roster);
  return UNITY_END();
}
