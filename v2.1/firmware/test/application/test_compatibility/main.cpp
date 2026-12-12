#include <unity.h>
#include <access_registry.h>
#include "registry_fixture.h"

void setUp() {}
void tearDown() {}

void temporaryLegacy() {
  FakeStore storage;
  Registry r(storage);
  TEST_ASSERT_TRUE(!r.legacyActive(true));
  setup(r);
  TEST_ASSERT_TRUE(!r.legacyActive(true));
  TEST_ASSERT_TRUE(r.grant(id(1), req(1), 1, phone(2)).status == Status::Ok);
  int writes = storage.writes;
  TEST_ASSERT_TRUE(r.setLegacy(id(2), req(2), 2, true, true).status == Status::Denied);
  TEST_ASSERT_TRUE(r.setLegacy(id(1), req(2), 2, true, false).status == Status::Denied);
  TEST_ASSERT_TRUE(r.setLegacy(id(1), req(2), 2, false, false).status == Status::Denied);
  TEST_ASSERT_TRUE(r.setLegacy(id(1), req(2), 1, true, true).status == Status::Stale);
  TEST_ASSERT_TRUE(r.setLegacy(id(1), {}, 2, true, true).status == Status::Invalid);
  TEST_ASSERT_TRUE(r.setLegacy(id(1), req(2), 2, false, true).revision == 2);
  TEST_ASSERT_TRUE(!r.legacyActive(true) && storage.writes == writes);
  const uint64_t tenantToken = r.pedToken(id(2));
  TEST_ASSERT_TRUE(r.setLegacy(id(1), req(3), 2, true, true).status == Status::Ok);
  TEST_ASSERT_TRUE(r.load(id(90)) == Status::Ok && r.legacyActive(true) && !r.legacyActive(false));
  writes = storage.writes;
  TEST_ASSERT_TRUE(r.setLegacy(id(1), req(3), 2, false, true).status == Status::Conflict);
  TEST_ASSERT_TRUE(r.setLegacy(id(1), req(3), 2, true, false).status == Status::Denied);
  TEST_ASSERT_TRUE(r.setLegacy(id(1), req(4), 3, true, true).revision == 3);
  TEST_ASSERT_TRUE(storage.writes == writes && r.state()->receiptCount == 2);
  TEST_ASSERT_TRUE(r.setLegacy(id(1), req(5), 3, false, true).status == Status::Ok);
  TEST_ASSERT_TRUE(r.load(id(90)) == Status::Ok && r.state()->legacy == Legacy::Disabled);
  writes = storage.writes;
  auto historical = r.setLegacy(id(1), req(3), 2, true, true);
  TEST_ASSERT_TRUE(historical.status == Status::Ok && historical.revision == 3);
  TEST_ASSERT_TRUE(r.setLegacy(id(1), req(4), 3, true, true).status == Status::Stale);
  TEST_ASSERT_TRUE(!r.legacyActive(true) && r.state()->revision == 4 && storage.writes == writes);
  TEST_ASSERT_TRUE(r.setLegacy(id(1), req(6), 4, true, true).status == Status::Ok);
  TEST_ASSERT_TRUE(r.recover(id(80), req(7), 5, phone(3), id(81)).status == Status::Ok);
  TEST_ASSERT_TRUE(r.load(id(90)) == Status::Ok && r.legacyActive(true));
  TEST_ASSERT_TRUE(r.setLegacy(id(1), req(8), 6, false, true).status == Status::Denied);
  TEST_ASSERT_TRUE(r.retireLegacy(id(3), req(9), 6).status == Status::Ok);
  TEST_ASSERT_TRUE(r.load(id(90)) == Status::Ok && !r.legacyActive(true));
  writes = storage.writes;
  TEST_ASSERT_TRUE(r.setLegacy(id(3), req(10), 7, true, true).status == Status::Denied);
  TEST_ASSERT_TRUE(r.setLegacy(id(3), req(11), 7, false, true).status == Status::Denied);
  TEST_ASSERT_TRUE(r.state()->legacy == Legacy::Retired && storage.writes == writes);
  TEST_ASSERT_TRUE(r.pedToken(id(2)) == tenantToken);
}

void interruptedLegacy() {
  for (bool turningOn : {false, true}) {
    FakeStore initial;
    Registry seed(initial);
    setup(seed, turningOn ? Legacy::Disabled : Legacy::Grace);
    for (int boundary = 1; boundary <= 3; ++boundary) {
      for (int fault = 0; fault < 3; ++fault) {
        FakeStore storage = initial;
        Registry registry(storage);
        TEST_ASSERT_TRUE(registry.load(id(90)) == Status::Ok);
        storage.writes = 0;
        if (fault == 0) storage.failBefore = boundary;
        if (fault == 1) storage.failAfter = boundary;
        if (fault == 2) storage.readFault = boundary;
        TEST_ASSERT_TRUE(registry.setLegacy(id(1), req(1), 1, turningOn, true).status == Status::Storage);
        TEST_ASSERT_TRUE(!registry.legacyActive(true) && !registry.state());
        storage.readFault = 0;
        Registry boot(storage);
        const auto loaded = boot.load(id(90));
        if (fault == 0 && boundary == 1) {
          TEST_ASSERT_TRUE(loaded == Status::Ok && boot.legacyActive(true) == !turningOn);
        } else if (fault != 0 && boundary == 3) {
          TEST_ASSERT_TRUE(loaded == Status::Ok && boot.legacyActive(true) == turningOn);
          const int writes = storage.writes;
          TEST_ASSERT_TRUE(boot.setLegacy(id(1), req(1), 1, turningOn, true).revision == 2);
          TEST_ASSERT_TRUE(storage.writes == writes);
        } else {
          TEST_ASSERT_TRUE(loaded == Status::Storage && !boot.legacyActive(true) && !boot.canProvision());
        }
      }
    }
  }
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(temporaryLegacy);
  RUN_TEST(interruptedLegacy);
  return UNITY_END();
}
