#include <unity.h>

#include "../support/devices.h"
#include "roster.h"

using namespace gate_access;
using testing::device;
using testing::id;

namespace {

const DeviceId kOwner = id(1);
const DeviceId kStranger = id(99);

Roster roster;

void assertChange(Status status, bool changed, Roster::Change actual) {
  TEST_ASSERT_EQUAL(static_cast<int>(status), static_cast<int>(actual.status));
  TEST_ASSERT_EQUAL(changed, actual.changed);
}

}  // namespace

void setUp() {
  roster.clear();
  roster.provision(device(1, "Owner"));
}

void tearDown() {}

void test_blank_roster_gives_no_role() {
  Roster blank;
  TEST_ASSERT_FALSE(blank.provisioned());
  TEST_ASSERT_EQUAL(static_cast<int>(Role::None), static_cast<int>(blank.role(kOwner)));
  TEST_ASSERT_FALSE(blank.mayOpenPedestrian(kOwner));
  assertChange(Status::Denied, false, blank.grant(kOwner, device(2)));
  TEST_ASSERT_TRUE(blank.isConsistent());
}

void test_provision_sets_the_owner_once() {
  TEST_ASSERT_TRUE(roster.provisioned());
  TEST_ASSERT_EQUAL_UINT32(1, roster.revision());
  TEST_ASSERT_EQUAL(static_cast<int>(Role::Owner), static_cast<int>(roster.role(kOwner)));
  TEST_ASSERT_TRUE(roster.mayOpenPedestrian(kOwner));
  assertChange(Status::Denied, false, roster.provision(device(2)));
  TEST_ASSERT_EQUAL_UINT32(1, roster.revision());
}

void test_provision_refuses_an_invalid_owner() {
  Roster blank;
  Device noLabel = device(1);
  noLabel.label[0] = 0;
  assertChange(Status::Invalid, false, blank.provision(noLabel));
  Device noId = device(1);
  noId.id.fill(0);
  assertChange(Status::Invalid, false, blank.provision(noId));
  Device noCertificate = device(1);
  noCertificate.certificateSize = 0;
  assertChange(Status::Invalid, false, blank.provision(noCertificate));
  TEST_ASSERT_FALSE(blank.provisioned());
}

void test_owner_grants_an_enabled_tenant() {
  assertChange(Status::Ok, true, roster.grant(kOwner, device(2, "Alice", "2B")));
  TEST_ASSERT_EQUAL_UINT32(2, roster.revision());
  TEST_ASSERT_EQUAL(1, roster.tenantCount());
  TEST_ASSERT_EQUAL_STRING("Alice", roster.tenant(0).device.label);
  TEST_ASSERT_EQUAL_STRING("2B", roster.tenant(0).device.unit);
  TEST_ASSERT_TRUE(roster.tenant(0).enabled);
  TEST_ASSERT_EQUAL(static_cast<int>(Role::Tenant), static_cast<int>(roster.role(id(2))));
  TEST_ASSERT_TRUE(roster.mayOpenPedestrian(id(2)));
}

void test_only_the_owner_changes_the_roster() {
  roster.grant(kOwner, device(2));
  assertChange(Status::Denied, false, roster.grant(id(2), device(3)));
  assertChange(Status::Denied, false, roster.grant(kStranger, device(3)));
  assertChange(Status::Denied, false, roster.revoke(id(2), id(2)));
  assertChange(Status::Denied, false, roster.setEnabled(id(2), id(2), false));
  TEST_ASSERT_EQUAL(1, roster.tenantCount());
  TEST_ASSERT_EQUAL_UINT32(2, roster.revision());
}

void test_repeating_a_grant_changes_nothing() {
  roster.grant(kOwner, device(2, "Alice"));
  assertChange(Status::Ok, false, roster.grant(kOwner, device(2, "Alice")));
  TEST_ASSERT_EQUAL(1, roster.tenantCount());
  TEST_ASSERT_EQUAL_UINT32(2, roster.revision());
}

void test_regrant_updates_details_and_keeps_enabled_flag() {
  roster.grant(kOwner, device(2, "Alice"));
  roster.setEnabled(kOwner, id(2), false);
  assertChange(Status::Ok, true, roster.grant(kOwner, device(2, "Alice phone", "3C")));
  TEST_ASSERT_EQUAL(1, roster.tenantCount());
  TEST_ASSERT_EQUAL_STRING("Alice phone", roster.tenant(0).device.label);
  TEST_ASSERT_FALSE(roster.tenant(0).enabled);
}

void test_owner_cannot_be_a_tenant() {
  assertChange(Status::Invalid, false, roster.grant(kOwner, device(1, "Again")));
  assertChange(Status::Invalid, false, roster.revoke(kOwner, kOwner));
  assertChange(Status::Invalid, false, roster.setEnabled(kOwner, kOwner, false));
  TEST_ASSERT_EQUAL(static_cast<int>(Role::Owner), static_cast<int>(roster.role(kOwner)));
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
  TEST_ASSERT_EQUAL_STRING("A", roster.tenant(0).device.label);
  TEST_ASSERT_EQUAL_STRING("C", roster.tenant(1).device.label);
  TEST_ASSERT_EQUAL(static_cast<int>(Role::None), static_cast<int>(roster.role(id(3))));
  TEST_ASSERT_TRUE(roster.isConsistent());
}

void test_revoking_a_missing_device_changes_nothing() {
  const Revision before = roster.revision();
  assertChange(Status::Ok, false, roster.revoke(kOwner, kStranger));
  TEST_ASSERT_EQUAL_UINT32(before, roster.revision());
}

void test_disabled_tenant_cannot_open() {
  roster.grant(kOwner, device(2));
  assertChange(Status::Ok, true, roster.setEnabled(kOwner, id(2), false));
  TEST_ASSERT_EQUAL(static_cast<int>(Role::Disabled), static_cast<int>(roster.role(id(2))));
  TEST_ASSERT_FALSE(roster.mayOpenPedestrian(id(2)));
  assertChange(Status::Ok, false, roster.setEnabled(kOwner, id(2), false));
  assertChange(Status::Ok, true, roster.setEnabled(kOwner, id(2), true));
  TEST_ASSERT_TRUE(roster.mayOpenPedestrian(id(2)));
}

void test_enabling_a_missing_device_is_not_found() {
  assertChange(Status::NotFound, false, roster.setEnabled(kOwner, kStranger, true));
}

void test_zero_id_has_no_role() {
  TEST_ASSERT_EQUAL(static_cast<int>(Role::None), static_cast<int>(roster.role(DeviceId())));
}

void test_clear_forgets_everything() {
  roster.grant(kOwner, device(2));
  roster.clear();
  TEST_ASSERT_FALSE(roster.provisioned());
  TEST_ASSERT_EQUAL(0, roster.tenantCount());
  TEST_ASSERT_EQUAL(static_cast<int>(Role::None), static_cast<int>(roster.role(kOwner)));
}

void test_text_rules() {
  TEST_ASSERT_TRUE(isValidText("Alice", kMaxLabelBytes, true));
  TEST_ASSERT_TRUE(isValidText("", kMaxUnitBytes, false));
  TEST_ASSERT_FALSE(isValidText("", kMaxLabelBytes, true));
  TEST_ASSERT_FALSE(isValidText(nullptr, kMaxLabelBytes, false));
  TEST_ASSERT_TRUE(isValidText("Zo\xc3\xab \xf0\x9f\x9a\xb6", kMaxLabelBytes, true));  // Accented letter and an emoji
  TEST_ASSERT_TRUE(isValidText("\xf0\x9f\x91\xa9\xe2\x80\x8d\xf0\x9f\x92\xbb", kMaxLabelBytes, true));  // Emoji joined by U+200D
  TEST_ASSERT_FALSE(isValidText(" Alice", kMaxLabelBytes, true));
  TEST_ASSERT_FALSE(isValidText("Alice ", kMaxLabelBytes, true));
  TEST_ASSERT_FALSE(isValidText("Al\tice", kMaxLabelBytes, true));
  TEST_ASSERT_FALSE(isValidText("Al\xc2\x85ice", kMaxLabelBytes, true));    // C1 control
  TEST_ASSERT_FALSE(isValidText("Al\xe2\x80\xaeice", kMaxLabelBytes, true));  // U+202E
  TEST_ASSERT_FALSE(isValidText("Al\xe2\x81\xa6ice", kMaxLabelBytes, true));  // U+2066
  TEST_ASSERT_FALSE(isValidText("Al\xd8\x9cice", kMaxLabelBytes, true));      // U+061C
  TEST_ASSERT_FALSE(isValidText("\xc0\xaf", kMaxLabelBytes, true));           // Overlong
  TEST_ASSERT_FALSE(isValidText("\xed\xa0\x80", kMaxLabelBytes, true));       // Surrogate
  TEST_ASSERT_FALSE(isValidText("\xe2\x82", kMaxLabelBytes, true));           // Truncated
  TEST_ASSERT_FALSE(isValidText("\xf4\x90\x80\x80", kMaxLabelBytes, true));   // Above U+10FFFF
}

void test_text_length_is_counted_in_bytes() {
  char text[kMaxLabelBytes + 2];
  memset(text, 'a', sizeof(text));
  text[kMaxLabelBytes] = 0;
  TEST_ASSERT_TRUE(isValidText(text, kMaxLabelBytes, true));
  text[kMaxLabelBytes] = 'a';
  text[kMaxLabelBytes + 1] = 0;
  TEST_ASSERT_FALSE(isValidText(text, kMaxLabelBytes, true));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_blank_roster_gives_no_role);
  RUN_TEST(test_provision_sets_the_owner_once);
  RUN_TEST(test_provision_refuses_an_invalid_owner);
  RUN_TEST(test_owner_grants_an_enabled_tenant);
  RUN_TEST(test_only_the_owner_changes_the_roster);
  RUN_TEST(test_repeating_a_grant_changes_nothing);
  RUN_TEST(test_regrant_updates_details_and_keeps_enabled_flag);
  RUN_TEST(test_owner_cannot_be_a_tenant);
  RUN_TEST(test_grant_refuses_a_seventeenth_tenant);
  RUN_TEST(test_revoke_removes_and_keeps_order);
  RUN_TEST(test_revoking_a_missing_device_changes_nothing);
  RUN_TEST(test_disabled_tenant_cannot_open);
  RUN_TEST(test_enabling_a_missing_device_is_not_found);
  RUN_TEST(test_zero_id_has_no_role);
  RUN_TEST(test_clear_forgets_everything);
  RUN_TEST(test_text_rules);
  RUN_TEST(test_text_length_is_counted_in_bytes);
  return UNITY_END();
}
