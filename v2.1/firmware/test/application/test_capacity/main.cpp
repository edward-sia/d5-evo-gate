#include <unity.h>
#include <access_registry.h>
#include "registry_fixture.h"

void setUp() {}
void tearDown() {}

Device largest(uint8_t n) {
  Device d = phone(n);
  d.derSize = kMaxDer;
  memset(d.label, 'x', kMaxLabel);
  memset(d.unit, 'y', kMaxUnit);
  return d;
}

void capacity() {
  static_assert(kMaxTenants == 16, "capacity test assumes sixteen tenants");
  FakeStore storage;
  Registry r(storage);
  TEST_ASSERT_TRUE(r.load(id(90)) == Status::Storage);
  TEST_ASSERT_TRUE(r.provision(id(90), largest(1), id(80)).status == Status::Ok);
  auto revision = [&] { return r.state()->revision; };
  for (uint8_t i = 0; i < 16; ++i) {
    TEST_ASSERT_TRUE(r.grant(id(1), req(i + 1), revision(), largest(i + 2)).status == Status::Ok);
    TEST_ASSERT_TRUE(r.acceptPed(id(i + 2), req(1), r.pedToken(id(i + 2))).status == Status::Ok);
  }
  TEST_ASSERT_TRUE(r.acceptPed(id(1), req(1), token(1)).status == Status::Ok);
  TEST_ASSERT_TRUE(r.revoke(id(1), req(100), revision(), id(7)).status == Status::Ok);
  TEST_ASSERT_TRUE(r.grant(id(1), req(101), revision(), largest(7)).status == Status::Ok);
  TEST_ASSERT_TRUE(r.acceptPed(id(7), req(2), token(7)).status == Status::Conflict);
  TEST_ASSERT_TRUE(r.acceptPed(id(7), req(2), r.pedToken(id(7))).status == Status::Ok);
  TEST_ASSERT_TRUE(r.load(id(90)) == Status::Ok);
  TEST_ASSERT_TRUE(r.pedToken(id(8)) == token(8, 2));
  TEST_ASSERT_TRUE(r.acceptPed(id(8), req(1), token(8)).status == Status::Conflict);
  TEST_ASSERT_TRUE(r.grant(id(1), req(17), revision(), phone(18)).status == Status::Full);
  for (uint8_t i = 0; i < 16; ++i)
    TEST_ASSERT_TRUE(r.setEnabled(id(1), req(18 + i), revision(), id(i + 2), false).status == Status::Ok);
  TEST_ASSERT_TRUE(r.grant(id(1), req(34), revision(), phone(18)).status == Status::Full);
  TEST_ASSERT_TRUE(r.setEnabled(id(1), req(35), revision(), id(2), true).status == Status::Ok);
  TEST_ASSERT_TRUE(r.revoke(id(1), req(36), revision(), id(3)).status == Status::Ok);
  TEST_ASSERT_TRUE(r.grant(id(1), req(37), revision(), largest(18)).status == Status::Ok);
  TEST_ASSERT_TRUE(r.acceptPed(id(18), req(1), r.pedToken(id(18))).status == Status::Ok);
  TEST_ASSERT_TRUE(r.recover(id(80), req(38), revision(), largest(19), id(81)).status == Status::Ok);
  TEST_ASSERT_TRUE(r.load(id(90)) == Status::Ok);
  TEST_ASSERT_TRUE(r.role(id(1)) == Role::None && r.role(id(19)) == Role::Owner);
  TEST_ASSERT_TRUE(r.role(id(2)) == Role::Tenant && r.role(id(18)) == Role::Tenant);
  for (uint8_t i = 4; i <= 17; ++i) TEST_ASSERT_TRUE(r.role(id(i)) == Role::Disabled);
  TEST_ASSERT_TRUE(r.state()->tenantCount == 16 && r.state()->revokedCount == 1);
  TEST_ASSERT_TRUE(r.acceptPed(id(19), req(1), r.pedToken(id(19))).status == Status::Ok);
  for (uint8_t i = 1; i < kMaxRevoked; ++i) {
    TEST_ASSERT_TRUE(r.recover(r.state()->recoveryVerifier, req(39 + i), revision(), largest(19 + i), id(81 + i)).status == Status::Ok);
  }
  TEST_ASSERT_TRUE(r.load(id(90)) == Status::Ok && !r.canRotateOwner());
  TEST_ASSERT_TRUE(storage.records.at(Record::Primary).size() == 16749);
  TEST_ASSERT_TRUE(storage.records.at(Record::PedPrimary).size() == 444);
}

void churn(bool changePhone) {
  FakeStore storage;
  Registry r(storage);
  setup(r);
  uint8_t key = 2;
  TEST_ASSERT_TRUE(r.grant(id(1), req(1), 1, largest(key)).status == Status::Ok);
  size_t full = 0;
  for (unsigned i = 0; i < 100; ++i) {
    auto rev = r.state()->revision;
    auto request = [](Revision value) {
      return RequestId{uint8_t(value >> 8), uint8_t(value)};
    };
    const uint64_t stale = r.pedToken(id(key));
    TEST_ASSERT_TRUE(r.acceptPed(id(key), req(1), stale).status == Status::Ok);
    TEST_ASSERT_TRUE(r.setEnabled(id(1), request(rev), rev, id(key), false).status == Status::Ok);
    TEST_ASSERT_TRUE(r.setEnabled(id(1), request(rev + 1), rev + 1, id(key), true).status == Status::Ok);
    TEST_ASSERT_TRUE(r.revoke(id(1), request(rev + 2), rev + 2, id(key)).status == Status::Ok);
    if (changePhone) ++key;
    TEST_ASSERT_TRUE(r.grant(id(1), request(rev + 3), rev + 3, largest(key)).status == Status::Ok);
    TEST_ASSERT_TRUE(r.load(id(90)) == Status::Ok && r.canRotateOwner());
    TEST_ASSERT_TRUE(r.acceptPed(id(key), req(2), stale).status == Status::Conflict);
    TEST_ASSERT_TRUE(r.state()->tenantCount == 1 && !r.state()->revokedCount);
    if (i < 2) continue;
    TEST_ASSERT_TRUE(r.state()->receiptCount == kMaxReceipts);
    size_t bytes = 0;
    for (const auto& record : storage.records) bytes += record.second.size();
    if (!full) full = bytes;
    TEST_ASSERT_TRUE(bytes == full && storage.records.size() == 6);
  }
  TEST_ASSERT_TRUE(r.grant(id(1), req(1), 1, largest(2)).status == Status::Stale);
}

void regrantSamePhone() { churn(false); }
void rotateTenantPhones() { churn(true); }

int main() {
  UNITY_BEGIN();
  RUN_TEST(capacity);
  RUN_TEST(regrantSamePhone);
  RUN_TEST(rotateTenantPhones);
  return UNITY_END();
}
