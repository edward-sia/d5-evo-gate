#include <unity.h>

#include "assert_enum.h"
#include "devices.h"
#include "domain/roster.h"

using namespace gate_access;
using testing::device;
using testing::id;

namespace {

const DeviceId kOwner = id(1);
const DeviceId kStranger = id(99);

Roster roster;

void assertChange(Status status, bool changed, Change actual) {
  TEST_ASSERT_ENUM(status, actual.status);
  TEST_ASSERT_EQUAL(changed, actual.changed);
}

}  // namespace

void setUp() {
  roster = Roster();
  roster.provision(device(1, "Owner"));
}

void tearDown() {}

void test_blank_roster_gives_no_role() {
  Roster blank;
  TEST_ASSERT_FALSE(blank.provisioned());
  TEST_ASSERT_ENUM(Role::None, blank.role(kOwner));
  TEST_ASSERT_FALSE(blank.mayOpenPedestrian(kOwner));
  assertChange(Status::Denied, false, blank.grant(kOwner, device(2)));
}

void test_provision_sets_the_owner_once() {
  TEST_ASSERT_TRUE(roster.provisioned());
  TEST_ASSERT_ENUM(Role::Owner, roster.role(kOwner));
  TEST_ASSERT_TRUE(roster.mayOpenPedestrian(kOwner));
  assertChange(Status::Denied, false, roster.provision(device(2)));
  TEST_ASSERT_TRUE(roster.owner() == device(1, "Owner"));
}

void test_provision_refuses_an_invalid_owner() {
  Roster blank;
  assertChange(Status::Invalid, false, blank.provision(Device()));
  TEST_ASSERT_FALSE(blank.provisioned());
}

void test_owner_grants_an_enabled_tenant() {
  assertChange(Status::Ok, true, roster.grant(kOwner, device(2, "Alice", "2B")));
  TEST_ASSERT_EQUAL(1, roster.tenantCount());
  TEST_ASSERT_TRUE(roster.tenant(0).device == device(2, "Alice", "2B"));
  TEST_ASSERT_TRUE(roster.tenant(0).enabled);
  TEST_ASSERT_ENUM(Role::Tenant, roster.role(id(2)));
  TEST_ASSERT_TRUE(roster.mayOpenPedestrian(id(2)));
}

void test_only_the_owner_changes_the_roster() {
  roster.grant(kOwner, device(2));
  assertChange(Status::Denied, false, roster.grant(id(2), device(3)));
  assertChange(Status::Denied, false, roster.grant(kStranger, device(3)));
  assertChange(Status::Denied, false, roster.revoke(id(2), id(2)));
  assertChange(Status::Denied, false, roster.setEnabled(id(2), id(2), false));
  TEST_ASSERT_EQUAL(1, roster.tenantCount());
  TEST_ASSERT_TRUE(roster.tenant(0).enabled);
}

void test_repeating_a_grant_changes_nothing() {
  roster.grant(kOwner, device(2, "Alice"));
  assertChange(Status::Ok, false, roster.grant(kOwner, device(2, "Alice")));
  TEST_ASSERT_EQUAL(1, roster.tenantCount());
}

void test_regrant_updates_details_and_keeps_enabled_flag() {
  roster.grant(kOwner, device(2, "Alice"));
  roster.setEnabled(kOwner, id(2), false);
  assertChange(Status::Ok, true, roster.grant(kOwner, device(2, "Alice phone", "3C")));
  TEST_ASSERT_EQUAL(1, roster.tenantCount());
  TEST_ASSERT_EQUAL_STRING("Alice phone", roster.tenant(0).device.label());
  TEST_ASSERT_FALSE(roster.tenant(0).enabled);
}

void test_grant_refuses_an_invalid_device() {
  assertChange(Status::Invalid, false, roster.grant(kOwner, Device()));
  TEST_ASSERT_EQUAL(0, roster.tenantCount());
}

void test_owner_cannot_be_a_tenant() {
  assertChange(Status::Invalid, false, roster.grant(kOwner, device(1, "Again")));
  assertChange(Status::Invalid, false, roster.revoke(kOwner, kOwner));
  assertChange(Status::Invalid, false, roster.setEnabled(kOwner, kOwner, false));
  TEST_ASSERT_ENUM(Role::Owner, roster.role(kOwner));
}

void test_grant_refuses_a_seventeenth_tenant() {
  for (uint8_t i = 0; i < kMaxTenants; ++i) {
    assertChange(Status::Ok, true, roster.grant(kOwner, device(10 + i)));
  }
  assertChange(Status::Full, false, roster.grant(kOwner, device(50)));
  TEST_ASSERT_EQUAL(kMaxTenants, roster.tenantCount());
}

void test_revoke_removes_and_keeps_order() {
  roster.grant(kOwner, device(2, "A"));
  roster.grant(kOwner, device(3, "B"));
  roster.grant(kOwner, device(4, "C"));
  assertChange(Status::Ok, true, roster.revoke(kOwner, id(3)));
  TEST_ASSERT_EQUAL(2, roster.tenantCount());
  TEST_ASSERT_EQUAL_STRING("A", roster.tenant(0).device.label());
  TEST_ASSERT_EQUAL_STRING("C", roster.tenant(1).device.label());
  TEST_ASSERT_ENUM(Role::None, roster.role(id(3)));
}

void test_revoking_a_missing_device_changes_nothing() {
  assertChange(Status::Ok, false, roster.revoke(kOwner, kStranger));
}

void test_disabled_tenant_cannot_open() {
  roster.grant(kOwner, device(2));
  assertChange(Status::Ok, true, roster.setEnabled(kOwner, id(2), false));
  TEST_ASSERT_ENUM(Role::Disabled, roster.role(id(2)));
  TEST_ASSERT_FALSE(roster.mayOpenPedestrian(id(2)));
  assertChange(Status::Ok, false, roster.setEnabled(kOwner, id(2), false));
  assertChange(Status::Ok, true, roster.setEnabled(kOwner, id(2), true));
  TEST_ASSERT_TRUE(roster.mayOpenPedestrian(id(2)));
}

void test_enabling_a_missing_device_is_not_found() {
  assertChange(Status::NotFound, false, roster.setEnabled(kOwner, kStranger, true));
}

void test_zero_id_has_no_role() { TEST_ASSERT_ENUM(Role::None, roster.role(DeviceId())); }

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_blank_roster_gives_no_role);
  RUN_TEST(test_provision_sets_the_owner_once);
  RUN_TEST(test_provision_refuses_an_invalid_owner);
  RUN_TEST(test_owner_grants_an_enabled_tenant);
  RUN_TEST(test_only_the_owner_changes_the_roster);
  RUN_TEST(test_repeating_a_grant_changes_nothing);
  RUN_TEST(test_regrant_updates_details_and_keeps_enabled_flag);
  RUN_TEST(test_grant_refuses_an_invalid_device);
  RUN_TEST(test_owner_cannot_be_a_tenant);
  RUN_TEST(test_grant_refuses_a_seventeenth_tenant);
  RUN_TEST(test_revoke_removes_and_keeps_order);
  RUN_TEST(test_revoking_a_missing_device_changes_nothing);
  RUN_TEST(test_disabled_tenant_cannot_open);
  RUN_TEST(test_enabling_a_missing_device_is_not_found);
  RUN_TEST(test_zero_id_has_no_role);
  return UNITY_END();
}
