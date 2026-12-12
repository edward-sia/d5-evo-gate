#include <unity.h>
#include "domain/membership.h"
#include "domain/movement.h"
#include <cstring>

using namespace access_v2;

void setUp() {}
void tearDown() {}

static Device member(uint8_t id) {
  Device device{};
  device.id[0] = device.der[0] = id;
  device.derSize = 1;
  strcpy(device.label, "Phone");
  return device;
}

static State enrolled() {
  State state{};
  state.owner = member(1);
  state.owner.enabled = true;
  state.owner.generation = state.revision = 1;
  return state;
}

static bool suppliedDigest(const Id&, Revision, const MembershipChange&, Receipt& receipt) {
  return receipt.digest != Id{};
}

void test_receipt_precedes_stale_revision_and_never_replays_a_change() {
  auto state = enrolled();
  const auto tenant = member(2);
  const MembershipChange grant{Operation::Grant, &tenant};
  const MembershipChange disable{Operation::Disable, nullptr, &tenant.id};
  Receipt receipt{};
  receipt.actor = state.owner.id;
  receipt.request[0] = 1;
  receipt.digest[0] = 1;
  TEST_ASSERT_TRUE(applyChange(state, grant, 1, receipt, suppliedDigest).status == Status::Ok);
  Receipt second = receipt;
  second.request[0] = second.digest[0] = 2;
  TEST_ASSERT_TRUE(applyChange(state, disable, 2, second, suppliedDigest).status == Status::Ok);
  const Result replay = applyChange(state, grant, 1, receipt, suppliedDigest);
  TEST_ASSERT_TRUE(replay.status == Status::Ok && replay.revision == 2);
  TEST_ASSERT_TRUE(state.revision == 3 && state.receiptCount == 2);
  TEST_ASSERT_TRUE(roleOf(state, tenant.id) == Role::Disabled);
  receipt.digest[0] = 3;
  TEST_ASSERT_TRUE(applyChange(state, grant, 1, receipt, suppliedDigest).status == Status::Conflict);
}

void test_unauthorized_or_invalid_commands_do_not_attempt_receipt_hashing() {
  auto state = enrolled();
  const auto tenant = member(2);
  const MembershipChange grant{Operation::Grant, &tenant};
  Receipt receipt{};
  receipt.actor = tenant.id;
  receipt.request[0] = 1;
  TEST_ASSERT_TRUE(applyChange(state, grant, 1, receipt, suppliedDigest).status == Status::Denied);
  receipt.actor = state.owner.id;
  const MembershipChange invalid{Operation::Grant};
  TEST_ASSERT_TRUE(applyChange(state, invalid, 1, receipt, suppliedDigest).status == Status::Invalid);
  TEST_ASSERT_TRUE(applyChange(state, grant, 1, receipt, suppliedDigest).status == Status::Storage);
  TEST_ASSERT_TRUE(state.revision == 1 && !state.tenantCount && !state.receiptCount);
}

void test_only_an_enabled_current_generation_can_reserve_movement() {
  auto state = enrolled();
  History history{};
  const auto owner = state.owner.id;
  const uint64_t first = nextToken(state, history, owner);
  TEST_ASSERT_EQUAL_UINT64((uint64_t(1) << 32) | 1, first);
  TEST_ASSERT_TRUE(reserveMovement(state, history, owner, RequestId{1}, first) == Status::Ok);
  TEST_ASSERT_TRUE(reserveMovement(state, history, owner, RequestId{2}, first) == Status::Conflict);
  TEST_ASSERT_TRUE(reserveMovement(state, history, owner, RequestId{1}, first + 1) == Status::Conflict);
  TEST_ASSERT_TRUE(reserveMovement(state, history, Id{2}, RequestId{2}, first) == Status::Denied);
  TEST_ASSERT_EQUAL_UINT64(first + 1, nextToken(state, history, owner));
}

void test_retired_legacy_cannot_be_reactivated_by_a_prior_receipt() {
  auto state = enrolled();
  Receipt first{};
  first.actor = state.owner.id;
  first.request[0] = first.digest[0] = 1;
  TEST_ASSERT_TRUE(applyChange(state, {Operation::LegacyOn}, 1, first, suppliedDigest).status == Status::Ok);
  Receipt retire = first;
  retire.request[0] = retire.digest[0] = 2;
  TEST_ASSERT_TRUE(applyChange(state, {Operation::Retire}, 2, retire, suppliedDigest).status == Status::Ok);
  TEST_ASSERT_TRUE(applyChange(state, {Operation::LegacyOn}, 1, first, suppliedDigest).status == Status::Denied);
  first.request[0] = first.digest[0] = 3;
  TEST_ASSERT_TRUE(applyChange(state, {Operation::LegacyOn}, 3, first, suppliedDigest).status == Status::Denied);
  TEST_ASSERT_TRUE(state.legacy == Legacy::Retired && state.revision == 3);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_receipt_precedes_stale_revision_and_never_replays_a_change);
  RUN_TEST(test_unauthorized_or_invalid_commands_do_not_attempt_receipt_hashing);
  RUN_TEST(test_only_an_enabled_current_generation_can_reserve_movement);
  RUN_TEST(test_retired_legacy_cannot_be_reactivated_by_a_prior_receipt);
  return UNITY_END();
}
