#include <unity.h>

#include "application/access_registry.h"
#include "assert_enum.h"
#include "devices.h"

using namespace gate_access;
using testing::device;
using testing::id;

namespace {

class MemoryRosterRepository final : public RosterRepository {
 public:
  Roster saved;
  bool present = false;
  bool damaged = false;
  bool failLoads = false;
  bool failSaves = false;
  bool failErase = false;
  int saves = 0;

  LoadResult load(Roster& out) override {
    out = Roster();
    if (failLoads || damaged) return LoadResult::Failed;
    if (!present) return LoadResult::Missing;
    out = saved;
    return LoadResult::Found;
  }

  bool save(const Roster& roster) override {
    ++saves;
    if (failSaves) return false;
    saved = roster;
    present = true;
    return true;
  }

  bool erase() override {
    if (failErase) return false;
    *this = MemoryRosterRepository();
    return true;
  }
};

const DeviceId kOwner = id(1);
MemoryRosterRepository repository;
AccessRegistry registry(repository);

void provisionWithOneTenant() {
  TEST_ASSERT_ENUM(AccessRegistry::State::Blank, registry.load());
  TEST_ASSERT_ENUM(Status::Ok, registry.provision(device(1, "Owner")));
  TEST_ASSERT_ENUM(Status::Ok, registry.grant(kOwner, device(2, "Alice")));
}

bool mayOpen(const DeviceId& id) { return registry.roster().mayOpenPedestrian(id); }

}  // namespace

void setUp() {
  repository = MemoryRosterRepository();
  registry.load();
}

void tearDown() {}

void test_nothing_saved_means_blank() {
  TEST_ASSERT_ENUM(AccessRegistry::State::Blank, registry.load());
  TEST_ASSERT_FALSE(mayOpen(kOwner));
  TEST_ASSERT_ENUM(Status::Denied, registry.grant(kOwner, device(2)));
}

void test_load_failure_means_unavailable() {
  repository.failLoads = true;
  TEST_ASSERT_ENUM(AccessRegistry::State::Unavailable, registry.load());
  TEST_ASSERT_ENUM(Status::Storage, registry.provision(device(1, "Owner")));
  TEST_ASSERT_ENUM(Status::Storage, registry.grant(kOwner, device(2)));
  TEST_ASSERT_ENUM(Status::Storage, registry.revoke(kOwner, id(2)));
  TEST_ASSERT_ENUM(Status::Storage, registry.setEnabled(kOwner, id(2), false));
  TEST_ASSERT_EQUAL(0, repository.saves);
}

void test_damaged_record_is_unavailable_and_not_blank() {
  repository.damaged = true;
  TEST_ASSERT_ENUM(AccessRegistry::State::Unavailable, registry.load());
  TEST_ASSERT_ENUM(Status::Storage, registry.provision(device(1, "Owner")));
  TEST_ASSERT_EQUAL(0, repository.saves);
}

void test_provision_and_grant_survive_a_reload() {
  provisionWithOneTenant();
  TEST_ASSERT_ENUM(AccessRegistry::State::Ready, registry.state());

  AccessRegistry restarted(repository);
  TEST_ASSERT_ENUM(AccessRegistry::State::Ready, restarted.load());
  TEST_ASSERT_ENUM(Role::Owner, restarted.roster().role(kOwner));
  TEST_ASSERT_TRUE(restarted.roster().mayOpenPedestrian(id(2)));
}

void test_second_provision_is_denied() {
  provisionWithOneTenant();
  TEST_ASSERT_ENUM(Status::Denied, registry.provision(device(5, "Other owner")));
  TEST_ASSERT_ENUM(Role::Owner, registry.roster().role(kOwner));
}

void test_unchanged_request_does_not_save() {
  provisionWithOneTenant();
  const int before = repository.saves;
  TEST_ASSERT_ENUM(Status::Ok, registry.grant(kOwner, device(2, "Alice")));
  TEST_ASSERT_ENUM(Status::Ok, registry.revoke(kOwner, id(9)));
  TEST_ASSERT_ENUM(Status::Ok, registry.setEnabled(kOwner, id(2), true));
  TEST_ASSERT_EQUAL(before, repository.saves);
}

void test_refused_request_does_not_save() {
  provisionWithOneTenant();
  const int before = repository.saves;
  TEST_ASSERT_ENUM(Status::Denied, registry.grant(id(2), device(3)));
  TEST_ASSERT_ENUM(Status::NotFound, registry.setEnabled(kOwner, id(9), false));
  TEST_ASSERT_EQUAL(before, repository.saves);
}

void test_failed_save_restores_the_saved_roster() {
  provisionWithOneTenant();
  repository.failSaves = true;
  TEST_ASSERT_ENUM(Status::Storage, registry.revoke(kOwner, id(2)));
  TEST_ASSERT_ENUM(AccessRegistry::State::Ready, registry.state());
  TEST_ASSERT_TRUE(mayOpen(id(2)));
}

void test_failed_first_save_stays_blank() {
  repository.failSaves = true;
  TEST_ASSERT_ENUM(Status::Storage, registry.provision(device(1, "Owner")));
  TEST_ASSERT_ENUM(AccessRegistry::State::Blank, registry.state());
  TEST_ASSERT_FALSE(mayOpen(kOwner));
}

void test_failed_save_and_reload_refuses_everyone() {
  provisionWithOneTenant();
  repository.failSaves = true;
  repository.failLoads = true;
  TEST_ASSERT_ENUM(Status::Storage, registry.grant(kOwner, device(3)));
  TEST_ASSERT_ENUM(AccessRegistry::State::Unavailable, registry.state());
  TEST_ASSERT_ENUM(Role::None, registry.roster().role(kOwner));
  TEST_ASSERT_FALSE(mayOpen(id(2)));

  repository.failSaves = repository.failLoads = false;
  TEST_ASSERT_ENUM(AccessRegistry::State::Ready, registry.load());
  TEST_ASSERT_TRUE(mayOpen(id(2)));
}

void test_erase_returns_to_blank() {
  provisionWithOneTenant();
  TEST_ASSERT_ENUM(Status::Ok, registry.erase());
  TEST_ASSERT_ENUM(AccessRegistry::State::Blank, registry.state());
  TEST_ASSERT_FALSE(mayOpen(kOwner));
  TEST_ASSERT_ENUM(Status::Ok, registry.provision(device(7, "New owner")));
}

void test_erase_recovers_a_damaged_record() {
  repository.damaged = true;
  TEST_ASSERT_ENUM(AccessRegistry::State::Unavailable, registry.load());
  TEST_ASSERT_ENUM(Status::Ok, registry.erase());
  TEST_ASSERT_ENUM(AccessRegistry::State::Blank, registry.state());
}

void test_failed_erase_reports_storage() {
  provisionWithOneTenant();
  repository.failErase = true;
  TEST_ASSERT_ENUM(Status::Storage, registry.erase());
  TEST_ASSERT_TRUE(mayOpen(kOwner));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_nothing_saved_means_blank);
  RUN_TEST(test_load_failure_means_unavailable);
  RUN_TEST(test_damaged_record_is_unavailable_and_not_blank);
  RUN_TEST(test_provision_and_grant_survive_a_reload);
  RUN_TEST(test_second_provision_is_denied);
  RUN_TEST(test_unchanged_request_does_not_save);
  RUN_TEST(test_refused_request_does_not_save);
  RUN_TEST(test_failed_save_restores_the_saved_roster);
  RUN_TEST(test_failed_first_save_stays_blank);
  RUN_TEST(test_failed_save_and_reload_refuses_everyone);
  RUN_TEST(test_erase_returns_to_blank);
  RUN_TEST(test_erase_recovers_a_damaged_record);
  RUN_TEST(test_failed_erase_reports_storage);
  return UNITY_END();
}
