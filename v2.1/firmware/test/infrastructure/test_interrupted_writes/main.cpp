#include <unity.h>
#include <access_registry.h>
#include "registry_fixture.h"

void setUp() {}
void tearDown() {}

void damageAndPowerLoss() {
  FakeStore initial;
  Registry seed(initial);
  setup(seed, Legacy::Grace);
  TEST_ASSERT_TRUE(seed.grant(id(1), req(1), 1, phone(2)).status == Status::Ok);
  for (Record key : {Record::Primary, Record::Mirror, Record::Seal,
                     Record::PedPrimary, Record::PedMirror, Record::PedSeal}) {
    for (int damage = 0; damage < 4; ++damage) {
      FakeStore storage = initial;
      if (damage == 0) storage.records.erase(key);
      if (damage == 1) storage.records[key][0] ^= 1;
      if (damage == 2) storage.records[key].pop_back();
      if (damage == 3) storage.records[key].push_back(0);
      Registry broken(storage);
      TEST_ASSERT_TRUE(broken.load(id(90)) == Status::Storage && !broken.canProvision());
      TEST_ASSERT_TRUE(broken.role(id(2)) == Role::None);
    }
  }
  for (int operation = 0; operation < 5; ++operation) {
    for (int boundary = 1; boundary <= 3; ++boundary) {
      for (int fault = 0; fault < 3; ++fault) {
        FakeStore storage = initial;
        Registry registry(storage);
        TEST_ASSERT_TRUE(registry.load(id(90)) == Status::Ok);
        storage.writes = 0;
        if (fault == 0) storage.failBefore = boundary;
        if (fault == 1) storage.failAfter = boundary;
        if (fault == 2) storage.readFault = boundary;
        Result result = operation == 0 ? registry.revoke(id(1), req(2), 2, id(2))
                      : operation == 1 ? registry.retireLegacy(id(1), req(2), 2)
                      : operation == 2 ? registry.recover(id(80), req(2), 2, phone(3), id(81))
                      : operation == 3 ? registry.setEnabled(id(1), req(2), 2, id(2), false)
                                       : registry.grant(id(1), req(2), 2, phone(3));
        TEST_ASSERT_TRUE(result.status == Status::Storage);
        TEST_ASSERT_TRUE(!registry.state() && !registry.canProvision());
        storage.readFault = 0;
        Registry reboot(storage);
        auto loaded = reboot.load(id(90));
        if (fault == 0 && boundary == 1) {
          TEST_ASSERT_TRUE(loaded == Status::Ok && reboot.state()->revision == 2);
        } else if (fault != 0 && boundary == 3) {
          TEST_ASSERT_TRUE(loaded == Status::Ok && reboot.state()->revision == 3);
          if (operation == 0) TEST_ASSERT_TRUE(!reboot.device(id(2)) && !reboot.isRevoked(id(2)));
          if (operation == 3) TEST_ASSERT_TRUE(reboot.role(id(2)) == Role::Disabled);
          if (operation == 4) TEST_ASSERT_TRUE(reboot.role(id(3)) == Role::Tenant);
          if (operation == 1) TEST_ASSERT_TRUE(reboot.state()->legacy == Legacy::Retired);
          if (operation == 2) TEST_ASSERT_TRUE(reboot.role(id(3)) == Role::Owner && reboot.isRevoked(id(1)));
        } else {
          TEST_ASSERT_TRUE(loaded == Status::Storage && !reboot.canProvision());
        }
      }
    }
  }
}

void enableReadFailures() {
  FakeStore initial;
  Registry seed(initial);
  setup(seed);
  TEST_ASSERT_TRUE(seed.grant(id(1), req(1), 1, phone(2)).status == Status::Ok);
  TEST_ASSERT_TRUE(seed.setEnabled(id(1), req(2), 2, id(2), false).status == Status::Ok);
  for (int read = 1; read <= 5; ++read) {
    FakeStore storage = initial;
    Registry registry(storage);
    TEST_ASSERT_TRUE(registry.load(id(90)) == Status::Ok);
    storage.reads = 0;
    storage.failRead = read;
    TEST_ASSERT_TRUE(registry.setEnabled(id(1), req(3), 3, id(2), true).status == Status::Storage);
    TEST_ASSERT_TRUE(!registry.state() && !registry.canProvision() && !registry.pedToken(id(2)));
    storage.failRead = 0;
    Registry reboot(storage);
    if (read < 3) {
      TEST_ASSERT_TRUE(reboot.load(id(90)) == Status::Storage && !reboot.canProvision());
    } else {
      TEST_ASSERT_TRUE(reboot.load(id(90)) == Status::Ok && reboot.role(id(2)) == Role::Tenant);
      int writes = storage.writes;
      TEST_ASSERT_TRUE(reboot.setEnabled(id(1), req(3), 3, id(2), true).revision == 4);
      TEST_ASSERT_TRUE(storage.writes == writes);
    }
  }
}

void interruptedProvisioning() {
  for (int boundary = 1; boundary <= 6; ++boundary) {
    FakeStore storage;
    Registry registry(storage);
    TEST_ASSERT_TRUE(registry.load(id(90)) == Status::Storage && registry.canProvision());
    storage.failAfter = boundary;
    TEST_ASSERT_TRUE(registry.provision(id(90), phone(1), id(80)).status == Status::Storage);
    TEST_ASSERT_TRUE(!registry.state());
    Registry reboot(storage);
    Status status = reboot.load(id(90));
    TEST_ASSERT_TRUE(!reboot.canProvision());
    if (boundary == 6) {
      TEST_ASSERT_TRUE(status == Status::Ok && reboot.role(id(1)) == Role::Owner);
    } else {
      TEST_ASSERT_TRUE(status == Status::Storage && reboot.role(id(1)) == Role::None);
    }
  }
}

void finalReadback() {
  for (bool ped : {false, true}) {
    FakeStore storage;
    Registry registry(storage);
    setup(registry);
    storage.damagePrimaryAtSeal = true;
    const auto result = ped ? registry.acceptPed(id(1), req(1), token(1))
                            : registry.grant(id(1), req(1), 1, phone(2));
    TEST_ASSERT_TRUE(result.status == Status::Storage && !registry.state());
  }
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(damageAndPowerLoss);
  RUN_TEST(enableReadFailures);
  RUN_TEST(interruptedProvisioning);
  RUN_TEST(finalReadback);
  return UNITY_END();
}
