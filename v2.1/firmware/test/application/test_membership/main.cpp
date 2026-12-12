#include <unity.h>
#include <access_registry.h>
#include "registry_fixture.h"

void setUp() {}
void tearDown() {}

void firstBootAndValidation() {
  FakeStore storage;
  Registry registry(storage);
  TEST_ASSERT_TRUE(!registry.canProvision() && !registry.state());
  TEST_ASSERT_TRUE(registry.provision(id(90), phone(1), id(80)).status != Status::Ok);
  storage.occupied = true;
  TEST_ASSERT_TRUE(registry.load(id(90)) == Status::Storage && !registry.canProvision());
  storage.occupied = false;
  TEST_ASSERT_TRUE(registry.load(id(90)) == Status::Storage && registry.canProvision());
  TEST_ASSERT_TRUE(registry.provision(id(91), phone(1), id(80)).status != Status::Ok);
  TEST_ASSERT_TRUE(registry.provision(id(90), phone(1), {}).status == Status::Invalid);
  TEST_ASSERT_TRUE(registry.provision(id(90), phone(1), id(80), Legacy::Retired).status == Status::Invalid);
  setup(registry);
  TEST_ASSERT_TRUE(registry.state()->legacy == Legacy::Disabled);
  TEST_ASSERT_TRUE(registry.provision(id(90), phone(2), id(81)).status != Status::Ok);
  TEST_ASSERT_TRUE(registry.grant(id(1), {}, 1, phone(2)).status == Status::Invalid);
  Device invalid = phone(2);
  invalid.derSize = kMaxDer + 1;
  TEST_ASSERT_TRUE(registry.grant(id(1), req(1), 1, invalid).status == Status::Invalid);
  invalid = phone(2);
  memset(invalid.label, 'a', sizeof(invalid.label));
  TEST_ASSERT_TRUE(registry.grant(id(1), req(1), 1, invalid).status == Status::Invalid);
  for (auto bad : {"", " leading", "trailing ", "a\xe2\x80\xaeZ", "a\xe2\x81\xa6", "\xc0\xaf", "\xed\xa0\x80", "\xf4\x90\x80\x80", "a\n", "\xc2\x80", "\xf0\x9f"}) {
    strcpy(invalid.label, bad);
    TEST_ASSERT_TRUE(registry.grant(id(1), req(1), 1, invalid).status == Status::Invalid);
  }
  TEST_ASSERT_TRUE(registry.grant(id(1), req(1), 1, phone(1)).status == Status::Conflict);
  TEST_ASSERT_TRUE(registry.state()->revision == 1);
  TEST_ASSERT_TRUE(registry.load(id(91)) == Status::Storage && !registry.canProvision());
  TEST_ASSERT_TRUE(!registry.state() && registry.role(id(1)) == Role::None);
}

void grantAndRevoke() {
  FakeStore storage;
  Registry registry(storage);
  setup(registry, Legacy::Grace);
  auto tenant = phone(2);
  strcpy(tenant.label, "Ren\xc3\xa9");
  strcat(tenant.label, "\xf0\x9f\x91\xa9\xe2\x80\x8d\xf0\x9f\x92\xbb");
  tenant.unit[0] = 0;
  auto sameLabel = tenant;
  sameLabel.id[31] = 1;
  sameLabel.der[0] = 3;
  TEST_ASSERT_TRUE(registry.grant(id(2), req(1), 1, tenant).status == Status::Denied);
  TEST_ASSERT_TRUE(registry.grant(id(1), req(1), 1, tenant).status == Status::Ok);
  int writes = storage.writes;
  Registry boot(storage);
  TEST_ASSERT_TRUE(boot.load(id(90)) == Status::Ok);
  TEST_ASSERT_TRUE(boot.role(tenant.id) == Role::Tenant);
  TEST_ASSERT_TRUE(!strcmp(boot.device(tenant.id)->label, tenant.label));
  TEST_ASSERT_TRUE(!boot.device(tenant.id)->unit[0]);
  TEST_ASSERT_TRUE(boot.grant(id(1), req(1), 1, tenant).revision == 2);
  TEST_ASSERT_TRUE(boot.grant(id(1), req(1), 1, sameLabel).status == Status::Conflict);
  TEST_ASSERT_TRUE(boot.revoke(id(1), req(1), 2, tenant.id).status == Status::Conflict);
  TEST_ASSERT_TRUE(boot.grant(id(1), req(2), 1, sameLabel).status == Status::Stale);
  TEST_ASSERT_TRUE(boot.grant(id(1), req(2), 2, tenant).status == Status::Conflict);
  TEST_ASSERT_TRUE(boot.grant(tenant.id, req(2), 2, sameLabel).status == Status::Denied);
  TEST_ASSERT_TRUE(boot.retireLegacy(tenant.id, req(2), 2).status == Status::Denied);
  TEST_ASSERT_TRUE(storage.writes == writes);
  TEST_ASSERT_TRUE(boot.grant(id(1), req(2), 2, sameLabel).status == Status::Ok);
  TEST_ASSERT_TRUE(boot.revoke(id(1), req(3), 3, boot.state()->tenants[0].id).status == Status::Ok);
  TEST_ASSERT_TRUE(boot.role(tenant.id) == Role::None && !boot.isRevoked(tenant.id));
  TEST_ASSERT_TRUE(boot.role(sameLabel.id) == Role::Tenant);
  TEST_ASSERT_TRUE(boot.retireLegacy(id(1), req(4), 4).status == Status::Ok);
  TEST_ASSERT_TRUE(boot.load(id(90)) == Status::Ok);
  TEST_ASSERT_TRUE(boot.state()->legacy == Legacy::Retired && boot.state()->revision == 5);
  TEST_ASSERT_TRUE(boot.revoke(id(1), req(3), 3, tenant.id).revision == 4);
  TEST_ASSERT_TRUE(boot.grant(id(1), req(1), 1, tenant).revision == 2);
  TEST_ASSERT_TRUE(!boot.device(tenant.id));
  TEST_ASSERT_TRUE(boot.grant(id(1), req(5), 5, tenant).status == Status::Ok);
  TEST_ASSERT_TRUE(boot.revoke(id(1), req(3), 3, tenant.id).revision == 4);
  TEST_ASSERT_TRUE(boot.role(tenant.id) == Role::Tenant && boot.state()->revokedCount == 0);
}

void ownerRotation() {
  FakeStore storage;
  Registry registry(storage);
  setup(registry, Legacy::Grace);
  TEST_ASSERT_TRUE(registry.grant(id(1), req(1), 1, phone(2)).status == Status::Ok);
  TEST_ASSERT_TRUE(registry.retireLegacy(id(1), req(2), 2).status == Status::Ok);
  TEST_ASSERT_TRUE(registry.replaceOwner(id(2), req(3), 3, phone(3), id(81)).status == Status::Denied);
  TEST_ASSERT_TRUE(registry.replaceOwner(id(1), req(3), 3, phone(2), id(81)).status == Status::Conflict);
  TEST_ASSERT_TRUE(registry.replaceOwner(id(1), req(3), 3, phone(3), id(80)).status == Status::Invalid);
  TEST_ASSERT_TRUE(registry.replaceOwner(registry.state()->owner.id, req(3), 3, phone(3), id(81)).status == Status::Ok);
  TEST_ASSERT_TRUE(registry.role(id(1)) == Role::None && registry.isRevoked(id(1)));
  TEST_ASSERT_TRUE(registry.role(id(3)) == Role::Owner);
  TEST_ASSERT_TRUE(registry.recover(id(80), req(4), 4, phone(4), id(82)).status == Status::Denied);
  TEST_ASSERT_TRUE(registry.recover(id(81), req(4), 4, phone(1), id(82)).status == Status::Revoked);
  TEST_ASSERT_TRUE(registry.recover(id(81), req(4), 4, phone(4), id(82)).status == Status::Ok);
  TEST_ASSERT_TRUE(registry.load(id(90)) == Status::Ok);
  TEST_ASSERT_TRUE(registry.role(id(4)) == Role::Owner && registry.role(id(2)) == Role::Tenant);
  TEST_ASSERT_TRUE(registry.isRevoked(id(1)) && registry.isRevoked(id(3)));
  TEST_ASSERT_TRUE(registry.state()->legacy == Legacy::Retired);
  TEST_ASSERT_TRUE(registry.recover(id(81), req(5), 5, phone(5), id(83)).status == Status::Denied);
}

void staleSnapshotAndReceiptWindow() {
  FakeStore storage;
  Registry registry(storage);
  setup(registry, Legacy::Grace);
  TEST_ASSERT_TRUE(registry.grant(id(1), req(1), 1, phone(2)).status == Status::Ok);
  const FakeStore before = storage;
  TEST_ASSERT_TRUE(registry.revoke(id(1), req(2), 2, id(2)).status == Status::Ok);
  TEST_ASSERT_TRUE(registry.retireLegacy(id(1), req(3), 3).status == Status::Ok);
  for (unsigned mask = 1; mask < 7; ++mask) {
    FakeStore damaged = storage;
    if (mask & 1) damaged.records[Record::Primary] = before.records.at(Record::Primary);
    if (mask & 2) damaged.records[Record::Mirror] = before.records.at(Record::Mirror);
    if (mask & 4) damaged.records[Record::Seal] = before.records.at(Record::Seal);
    Registry reboot(damaged);
    TEST_ASSERT_TRUE(reboot.load(id(90)) == Status::Storage && !reboot.canProvision());
    TEST_ASSERT_TRUE(reboot.role(id(2)) == Role::None);
  }
  for (uint8_t i = 0; i < kMaxReceipts; ++i) {
    Device tenant = phone(10 + i);
    TEST_ASSERT_TRUE(registry.grant(id(1), req(10 + i), registry.state()->revision, tenant).status == Status::Ok);
  }
  TEST_ASSERT_TRUE(registry.load(id(90)) == Status::Ok);
  TEST_ASSERT_TRUE(registry.grant(id(1), req(1), 1, phone(2)).status == Status::Stale);
  TEST_ASSERT_TRUE(registry.role(id(2)) == Role::None && registry.state()->legacy == Legacy::Retired);
}

void reserveRecovery() {
  FakeStore storage;
  Registry registry(storage);
  setup(registry);
  for (uint8_t i = 0; i < kMaxRevoked - 1; ++i) {
    TEST_ASSERT_TRUE(registry.replaceOwner(registry.state()->owner.id, req(i + 1), registry.state()->revision,
                                 phone(20 + i), id(100 + i)).status == Status::Ok);
  }
  auto current = registry.state()->revision;
  auto actor = registry.state()->owner.id;
  TEST_ASSERT_TRUE(registry.replaceOwner(actor, req(39), current, phone(71), id(150)).status == Status::Full);
  TEST_ASSERT_TRUE(registry.grant(actor, req(40), current, phone(70)).status == Status::Ok);
  TEST_ASSERT_TRUE(registry.canRotateOwner());
  TEST_ASSERT_TRUE(registry.recover(id(130), req(41), current + 1, phone(71), id(150)).status == Status::Ok);
  TEST_ASSERT_TRUE(registry.load(id(90)) == Status::Ok);
  TEST_ASSERT_TRUE(!registry.canRotateOwner());
  TEST_ASSERT_TRUE(registry.recover(id(150), req(42), current + 2, phone(72), id(151)).status == Status::Full);
  TEST_ASSERT_TRUE(registry.grant(id(71), req(43), current + 2, phone(1)).status == Status::Revoked);
  TEST_ASSERT_TRUE(registry.revoke(id(71), req(44), current + 2, id(70)).status == Status::Ok);
  TEST_ASSERT_TRUE(registry.grant(id(71), req(45), current + 3, phone(70)).status == Status::Ok);
  TEST_ASSERT_TRUE(registry.load(id(90)) == Status::Ok && !registry.canRotateOwner());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(firstBootAndValidation);
  RUN_TEST(grantAndRevoke);
  RUN_TEST(ownerRotation);
  RUN_TEST(staleSnapshotAndReceiptWindow);
  RUN_TEST(reserveRecovery);
  return UNITY_END();
}
