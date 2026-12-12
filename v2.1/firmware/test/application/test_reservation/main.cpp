#include <unity.h>
#include <access_registry.h>
#include "registry_fixture.h"

void setUp() {}
void tearDown() {}

void movement() {
  FakeStore storage;
  Registry registry(storage);
  setup(registry);
  TEST_ASSERT_TRUE(registry.pedToken(id(2)) == 0);
  TEST_ASSERT_TRUE(registry.acceptPed(id(2), req(1), token(1)).status == Status::Denied);
  TEST_ASSERT_TRUE(registry.acceptPed(id(1), {}, token(1)).status == Status::Invalid);
  TEST_ASSERT_TRUE(registry.grant(id(1), req(1), 1, phone(2)).status == Status::Ok);
  TEST_ASSERT_TRUE(registry.pedToken(id(1)) == token(1));
  TEST_ASSERT_TRUE(registry.acceptPed(id(1), req(1), token(1)).status == Status::Ok);
  for (uint8_t i = 1; i <= 20; ++i) {
    TEST_ASSERT_TRUE(registry.pedToken(id(2)) == token(2, i));
    auto result = registry.acceptPed(id(2), req(i), token(2, i));
    TEST_ASSERT_TRUE(result.status == Status::Ok && result.revision == 2);
  }
  int writes = storage.writes;
  TEST_ASSERT_TRUE(registry.load(id(90)) == Status::Ok);
  for (uint8_t i = 1; i <= 20; ++i)
    TEST_ASSERT_TRUE(registry.acceptPed(id(2), req(i), token(2, i)).status == Status::Conflict);
  TEST_ASSERT_TRUE(registry.acceptPed(id(2), req(20), token(2, 21)).status == Status::Conflict);
  TEST_ASSERT_TRUE(registry.acceptPed(id(2), req(21), token(2, 22)).status == Status::Conflict);
  TEST_ASSERT_TRUE(registry.acceptPed(id(2), req(21), token(1, 2)).status == Status::Conflict);
  TEST_ASSERT_TRUE(storage.writes == writes);
  TEST_ASSERT_TRUE(registry.pedToken(id(1)) == token(1, 2));
  TEST_ASSERT_TRUE(registry.acceptPed(id(2), req(21), token(2, 21)).status == Status::Ok);
}

void lifecycle() {
  FakeStore storage;
  Registry r(storage);
  setup(r);
  auto tenant = phone(2);
  tenant.enabled = false;
  tenant.generation = 99;
  TEST_ASSERT_TRUE(r.grant(id(1), req(1), 1, tenant).status == Status::Ok);
  TEST_ASSERT_TRUE(r.device(id(2))->enabled && r.device(id(2))->generation == 2);
  TEST_ASSERT_TRUE(r.setEnabled(id(2), req(2), 2, id(2), false).status == Status::Denied);
  TEST_ASSERT_TRUE(r.setEnabled(id(1), req(2), 2, id(1), false).status == Status::Invalid);
  TEST_ASSERT_TRUE(r.setEnabled(id(1), req(2), 2, id(2), false).status == Status::Ok);
  TEST_ASSERT_TRUE(r.load(id(90)) == Status::Ok);
  TEST_ASSERT_TRUE(r.role(id(2)) == Role::Disabled && !r.device(id(2))->enabled);
  TEST_ASSERT_TRUE(r.device(id(2))->generation == 3 && !r.pedToken(id(2)));
  int writes = storage.writes;
  TEST_ASSERT_TRUE(r.setEnabled(id(1), req(2), 2, id(2), false).revision == 3);
  TEST_ASSERT_TRUE(r.setEnabled(id(1), req(2), 2, id(2), true).status == Status::Conflict);
  TEST_ASSERT_TRUE(r.setEnabled(id(1), req(3), 2, id(2), false).status == Status::Stale);
  TEST_ASSERT_TRUE(r.setEnabled(id(1), req(3), 3, id(2), false).status == Status::Ok);
  TEST_ASSERT_TRUE(r.setEnabled(id(2), req(4), 3, id(2), true).status == Status::Denied);
  TEST_ASSERT_TRUE(r.grant(id(1), req(5), 3, tenant).status == Status::Conflict);
  TEST_ASSERT_TRUE(r.acceptPed(id(2), req(5), token(2)).status == Status::Denied);
  TEST_ASSERT_TRUE(storage.writes == writes && r.state()->revision == 3);
  TEST_ASSERT_TRUE(r.setEnabled(id(1), req(4), 3, id(2), true).status == Status::Ok);
  TEST_ASSERT_TRUE(r.setEnabled(id(1), req(3), 3, id(2), false).status == Status::Stale);
  TEST_ASSERT_TRUE(r.acceptPed(id(2), req(6), token(2)).status == Status::Conflict);
  TEST_ASSERT_TRUE(r.acceptPed(id(2), req(6), token(4)).status == Status::Ok);
  TEST_ASSERT_TRUE(r.revoke(id(1), req(7), 4, id(2)).status == Status::Ok);
  TEST_ASSERT_TRUE(r.load(id(90)) == Status::Ok && !r.device(id(2)));
  TEST_ASSERT_TRUE(r.state()->tenantCount == 0 && r.state()->revokedCount == 0);
  TEST_ASSERT_TRUE(r.grant(id(1), req(8), 5, tenant).status == Status::Ok);
  TEST_ASSERT_TRUE(r.load(id(90)) == Status::Ok && r.pedToken(id(2)) == token(6));
  TEST_ASSERT_TRUE(r.acceptPed(id(2), req(7), token(4, 2)).status == Status::Conflict);
  TEST_ASSERT_TRUE(r.acceptPed(id(2), req(8), token(6)).status == Status::Ok);
}

void failedMovementNeverAuthorizes() {
  FakeStore initial;
  Registry seed(initial);
  setup(seed);
  for (int boundary = 1; boundary <= 3; ++boundary) {
    for (int fault = 0; fault < 3; ++fault) {
      FakeStore storage = initial;
      Registry registry(storage);
      TEST_ASSERT_TRUE(registry.load(id(90)) == Status::Ok);
      storage.writes = 0;
      if (fault == 0) storage.failBefore = boundary;
      if (fault == 1) storage.failAfter = boundary;
      if (fault == 2) storage.readFault = boundary;
      TEST_ASSERT_TRUE(registry.acceptPed(id(1), req(1), token(1)).status == Status::Storage);
      TEST_ASSERT_TRUE(registry.role(id(1)) == Role::None);
      storage.readFault = 0;
      Registry reboot(storage);
      Status loaded = reboot.load(id(90));
      if (fault == 0 && boundary == 1) {
        TEST_ASSERT_TRUE(loaded == Status::Ok);
      } else if (fault != 0 && boundary == 3) {
        TEST_ASSERT_TRUE(loaded == Status::Ok);
        TEST_ASSERT_TRUE(reboot.acceptPed(id(1), req(1), token(1)).status == Status::Conflict);
      } else {
        TEST_ASSERT_TRUE(loaded == Status::Storage && !reboot.canProvision());
      }
    }
  }
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(movement);
  RUN_TEST(lifecycle);
  RUN_TEST(failedMovementNeverAuthorizes);
  return UNITY_END();
}
