#include <unity.h>
#include <access_registry.h>
#include "registry_fixture.h"

void setUp() {}
void tearDown() {}

#if defined(__APPLE__)
#include <CommonCrypto/CommonDigest.h>
#else
#include <openssl/sha.h>
#endif

void put32(std::vector<uint8_t>& bytes, size_t offset, uint32_t value) {
  for (unsigned i = 0; i < 4; ++i) bytes.at(offset + i) = uint8_t(value >> (24 - i * 8));
}

void reseal(FakeStore& storage, bool movement = false) {
  const auto& primary = storage.records.at(movement ? Record::PedPrimary : Record::Primary);
  storage.records.at(movement ? Record::PedMirror : Record::Mirror) = primary;
  auto& seal = storage.records.at(movement ? Record::PedSeal : Record::Seal);
#if defined(__APPLE__)
  TEST_ASSERT_NOT_NULL(CC_SHA256(primary.data(), static_cast<CC_LONG>(primary.size()), seal.data()));
#else
  TEST_ASSERT_NOT_NULL(SHA256(primary.data(), primary.size(), seal.data()));
#endif
}

void legacyRevisionLimit() {
  for (auto legacy : {Legacy::Grace, Legacy::Disabled}) {
    FakeStore storage;
    Registry r(storage);
    setup(r, legacy);
    auto& authority = storage.records.at(Record::Primary);
    put32(authority, 36, UINT32_MAX - 1);
    reseal(storage);
    TEST_ASSERT_TRUE(r.load(id(90)) == Status::Ok);
    if (legacy == Legacy::Grace) {
      TEST_ASSERT_TRUE(r.legacyActive(true) && !r.canRotateOwner());
      TEST_ASSERT_TRUE(r.grant(id(1), req(1), UINT32_MAX - 1, phone(2)).status == Status::Full);
      TEST_ASSERT_TRUE(r.setLegacy(id(1), req(2), UINT32_MAX - 1, false, true).status == Status::Ok);
      TEST_ASSERT_TRUE(r.load(id(90)) == Status::Ok && !r.legacyActive(true));
      TEST_ASSERT_TRUE(r.state()->legacy == Legacy::Disabled);
    } else {
      TEST_ASSERT_TRUE(r.setLegacy(id(1), req(1), UINT32_MAX - 1, true, true).status == Status::Full);
      TEST_ASSERT_TRUE(!r.legacyActive(true));
    }
  }
  FakeStore old;
  Registry r(old);
  setup(r, Legacy::Grace);
  put32(old.records.at(Record::Primary), 36, UINT32_MAX);
  reseal(old);
  TEST_ASSERT_TRUE(r.load(id(90)) == Status::Ok && !r.legacyActive(true) && !r.canSetLegacy(true));
}

void schemaAndExhaustion() {
  FakeStore initial;
  Registry r(initial);
  setup(r);
  TEST_ASSERT_TRUE(r.grant(id(1), req(1), 1, phone(2)).status == Status::Ok);
  const size_t firstFlag = 4 + 32 + 4 + 1 + 32 + 32 + 2 + 1 + 1 + strlen("Shared label") + 1 + strlen("Unit 1");
  const size_t secondFlag = firstFlag + 1 + 4 + 1 + 32 + 2 + 1 + 1 + strlen("Shared label") + 1 + strlen("Unit 1");
  for (int fault = 0; fault < 8; ++fault) {
    FakeStore broken = initial;
    auto& blob = broken.records.at(Record::Primary);
    if (fault == 0) blob.at(3) = 1;
    if (fault == 1) blob.at(firstFlag) = 0;
    if (fault == 2) blob.at(secondFlag) = 2;
    if (fault == 3) put32(blob, secondFlag + 1, 0);
    if (fault == 4) put32(blob, secondFlag + 1, 1);
    if (fault == 5) put32(blob, secondFlag + 1, 3);
    if (fault == 6) blob.at(secondFlag + 5) = 33;
    if (fault == 7) blob.at(secondFlag + 6) = 9;
    reseal(broken);
    Registry boot(broken);
    TEST_ASSERT_TRUE(boot.load(id(90)) == Status::Storage && !boot.canProvision());
  }
  TEST_ASSERT_TRUE(r.acceptPed(id(1), req(1), token(1)).status == Status::Ok);
  for (int fault = 0; fault < 5; ++fault) {
    FakeStore broken = initial;
    auto& ledger = broken.records.at(Record::PedPrimary);
    if (fault == 0) ledger.at(3) = 1;
    if (fault == 1) put32(ledger, 36, 3);
    if (fault == 2) put32(ledger, 40, 0);
    if (fault == 3) put32(ledger, 44, 0);
    if (fault == 4) memcpy(ledger.data() + 60, ledger.data() + 36, 24);
    reseal(broken, true);
    Registry boot(broken);
    TEST_ASSERT_TRUE(boot.load(id(90)) == Status::Storage && !boot.canProvision());
  }
  auto& ledger = initial.records.at(Record::PedPrimary);
  put32(ledger, 40, UINT32_MAX - 2);
  reseal(initial, true);
  TEST_ASSERT_TRUE(r.load(id(90)) == Status::Ok);
  TEST_ASSERT_TRUE(r.acceptPed(id(1), req(2), token(1, UINT32_MAX - 1)).status == Status::Ok);
  TEST_ASSERT_TRUE(r.load(id(90)) == Status::Ok);
  TEST_ASSERT_TRUE(r.pedToken(id(1)) == token(1, UINT32_MAX));
  int writes = initial.writes;
  TEST_ASSERT_TRUE(r.acceptPed(id(1), req(3), token(1, UINT32_MAX)).status == Status::Full);
  TEST_ASSERT_TRUE(initial.writes == writes);
  auto& authority = initial.records.at(Record::Primary);
  put32(authority, 36, UINT32_MAX - 1);
  authority.resize(secondFlag + 7);
  authority.back() = 0;
  reseal(initial);
  TEST_ASSERT_TRUE(r.load(id(90)) == Status::Ok);
  TEST_ASSERT_TRUE(r.setEnabled(id(1), req(4), UINT32_MAX - 1, id(2), false).status == Status::Ok);
  TEST_ASSERT_TRUE(r.load(id(90)) == Status::Ok);
  writes = initial.writes;
  TEST_ASSERT_TRUE(r.setEnabled(id(1), req(5), UINT32_MAX, id(2), true).status == Status::Full);
  TEST_ASSERT_TRUE(!r.canRotateOwner() && initial.writes == writes && r.role(id(2)) == Role::Disabled);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(legacyRevisionLimit);
  RUN_TEST(schemaAndExhaustion);
  return UNITY_END();
}
