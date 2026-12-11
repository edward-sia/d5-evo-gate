#include <unity.h>

#include <algorithm>
#include <vector>

#include "../support/devices.h"
#include "access_registry.h"

using namespace gate_access;
using testing::device;
using testing::id;

namespace {

class MemoryStore final : public RosterStore {
 public:
  std::vector<uint8_t> saved;
  bool present = false;
  bool failReads = false;
  bool failWrites = false;
  bool failErase = false;
  int writes = 0;

  StoreRead read(uint8_t* bytes, size_t capacity, size_t& size) override {
    size = 0;
    if (failReads || saved.size() > capacity) return StoreRead::Error;
    if (!present) return StoreRead::Missing;
    std::copy(saved.begin(), saved.end(), bytes);
    size = saved.size();
    return StoreRead::Found;
  }
  bool write(const uint8_t* bytes, size_t size) override {
    ++writes;
    if (failWrites) return false;
    saved.assign(bytes, bytes + size);
    present = true;
    return true;
  }
  bool erase() override {
    if (failErase) return false;
    saved.clear();
    present = false;
    return true;
  }
};

const DeviceId kOwner = id(1);
MemoryStore store;
AccessRegistry registry(store);

void assertStatus(Status expected, Status actual) {
  TEST_ASSERT_EQUAL(static_cast<int>(expected), static_cast<int>(actual));
}

void assertState(AccessRegistry::State expected, AccessRegistry::State actual) {
  TEST_ASSERT_EQUAL(static_cast<int>(expected), static_cast<int>(actual));
}

void provisionWithOneTenant() {
  assertState(AccessRegistry::State::Blank, registry.load());
  assertStatus(Status::Ok, registry.provision(device(1, "Owner")));
  assertStatus(Status::Ok, registry.grant(kOwner, device(2, "Alice")));
}

}  // namespace

void setUp() {
  store = MemoryStore();
  registry.load();
}

void tearDown() {}

void test_nothing_saved_means_blank() {
  assertState(AccessRegistry::State::Blank, registry.load());
  TEST_ASSERT_FALSE(registry.mayOpenPedestrian(kOwner));
  assertStatus(Status::Denied, registry.grant(kOwner, device(2)));
}

void test_read_error_means_unavailable() {
  store.failReads = true;
  assertState(AccessRegistry::State::Unavailable, registry.load());
  assertStatus(Status::Storage, registry.provision(device(1, "Owner")));
  assertStatus(Status::Storage, registry.grant(kOwner, device(2)));
}

void test_damaged_record_is_unavailable_and_not_blank() {
  store.present = true;
  store.saved = {'N', 'H', 'R', 1, 0};
  assertState(AccessRegistry::State::Unavailable, registry.load());
  assertStatus(Status::Storage, registry.provision(device(1, "Owner")));
  TEST_ASSERT_EQUAL(0, store.writes);
}

void test_provision_and_grant_survive_a_reload() {
  provisionWithOneTenant();
  assertState(AccessRegistry::State::Ready, registry.state());

  AccessRegistry restarted(store);
  assertState(AccessRegistry::State::Ready, restarted.load());
  TEST_ASSERT_EQUAL(static_cast<int>(Role::Owner), static_cast<int>(restarted.role(kOwner)));
  TEST_ASSERT_TRUE(restarted.mayOpenPedestrian(id(2)));
  TEST_ASSERT_EQUAL_UINT32(2, restarted.roster().revision());
}

void test_second_provision_is_denied() {
  provisionWithOneTenant();
  assertStatus(Status::Denied, registry.provision(device(5, "Other owner")));
  TEST_ASSERT_EQUAL(static_cast<int>(Role::Owner), static_cast<int>(registry.role(kOwner)));
}

void test_unchanged_request_does_not_write() {
  provisionWithOneTenant();
  const int before = store.writes;
  assertStatus(Status::Ok, registry.grant(kOwner, device(2, "Alice")));
  assertStatus(Status::Ok, registry.revoke(kOwner, id(9)));
  assertStatus(Status::Ok, registry.setEnabled(kOwner, id(2), true));
  TEST_ASSERT_EQUAL(before, store.writes);
}

void test_refused_request_does_not_write() {
  provisionWithOneTenant();
  const int before = store.writes;
  assertStatus(Status::Denied, registry.grant(id(2), device(3)));
  assertStatus(Status::NotFound, registry.setEnabled(kOwner, id(9), false));
  TEST_ASSERT_EQUAL(before, store.writes);
}

void test_failed_save_restores_the_saved_roster() {
  provisionWithOneTenant();
  store.failWrites = true;
  assertStatus(Status::Storage, registry.revoke(kOwner, id(2)));
  assertState(AccessRegistry::State::Ready, registry.state());
  TEST_ASSERT_TRUE(registry.mayOpenPedestrian(id(2)));
  TEST_ASSERT_EQUAL_UINT32(2, registry.roster().revision());
}

void test_failed_first_save_stays_blank() {
  store.failWrites = true;
  assertStatus(Status::Storage, registry.provision(device(1, "Owner")));
  assertState(AccessRegistry::State::Blank, registry.state());
  TEST_ASSERT_FALSE(registry.mayOpenPedestrian(kOwner));
}

void test_failed_save_and_reload_refuses_everyone() {
  provisionWithOneTenant();
  store.failWrites = true;
  store.failReads = true;
  assertStatus(Status::Storage, registry.grant(kOwner, device(3)));
  assertState(AccessRegistry::State::Unavailable, registry.state());
  TEST_ASSERT_EQUAL(static_cast<int>(Role::None), static_cast<int>(registry.role(kOwner)));
  TEST_ASSERT_FALSE(registry.mayOpenPedestrian(id(2)));

  store.failWrites = store.failReads = false;
  assertState(AccessRegistry::State::Ready, registry.load());
  TEST_ASSERT_TRUE(registry.mayOpenPedestrian(id(2)));
}

void test_erase_returns_to_blank() {
  provisionWithOneTenant();
  assertStatus(Status::Ok, registry.erase());
  assertState(AccessRegistry::State::Blank, registry.state());
  TEST_ASSERT_FALSE(registry.mayOpenPedestrian(kOwner));
  assertStatus(Status::Ok, registry.provision(device(7, "New owner")));
}

void test_erase_recovers_a_damaged_record() {
  store.present = true;
  store.saved = {1, 2, 3};
  assertState(AccessRegistry::State::Unavailable, registry.load());
  assertStatus(Status::Ok, registry.erase());
  assertState(AccessRegistry::State::Blank, registry.state());
}

void test_failed_erase_reports_storage() {
  provisionWithOneTenant();
  store.failErase = true;
  assertStatus(Status::Storage, registry.erase());
  TEST_ASSERT_TRUE(registry.mayOpenPedestrian(kOwner));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_nothing_saved_means_blank);
  RUN_TEST(test_read_error_means_unavailable);
  RUN_TEST(test_damaged_record_is_unavailable_and_not_blank);
  RUN_TEST(test_provision_and_grant_survive_a_reload);
  RUN_TEST(test_second_provision_is_denied);
  RUN_TEST(test_unchanged_request_does_not_write);
  RUN_TEST(test_refused_request_does_not_write);
  RUN_TEST(test_failed_save_restores_the_saved_roster);
  RUN_TEST(test_failed_first_save_stays_blank);
  RUN_TEST(test_failed_save_and_reload_refuses_everyone);
  RUN_TEST(test_erase_returns_to_blank);
  RUN_TEST(test_erase_recovers_a_damaged_record);
  RUN_TEST(test_failed_erase_reports_storage);
  return UNITY_END();
}
