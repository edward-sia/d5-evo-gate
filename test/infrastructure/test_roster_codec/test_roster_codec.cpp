#include <string.h>
#include <unity.h>

#include <vector>

#include "devices.h"
#include "infrastructure/roster_codec.h"

using namespace gate_access;
using testing::device;
using testing::id;

namespace {

const DeviceId kOwner = id(1);
const size_t kOwnerLabelOffset = 4 + 32 + 1;
const size_t kTenantCountOffset = kOwnerLabelOffset + strlen("Owner") + 1;
const size_t kFirstTenantOffset = kTenantCountOffset + 1;

Roster roster;
Roster decoded;

std::vector<uint8_t> encode(const Roster& r) {
  std::vector<uint8_t> bytes(kMaxEncodedRosterBytes);
  const size_t size = encodeRoster(r, bytes.data(), bytes.size());
  TEST_ASSERT_NOT_EQUAL(0, size);
  bytes.resize(size);
  return bytes;
}

bool decode(const std::vector<uint8_t>& bytes) { return decodeRoster(bytes.data(), bytes.size(), decoded); }

}  // namespace

void setUp() {
  roster = Roster();
  decoded = Roster();
  roster.provision(device(1, "Owner"));
  roster.grant(kOwner, device(2, "Alice", "2B"));
  roster.grant(kOwner, device(3, "Bob"));
  roster.setEnabled(kOwner, id(3), false);
}

void tearDown() {}

void test_round_trip_keeps_every_field() {
  TEST_ASSERT_TRUE(decode(encode(roster)));
  TEST_ASSERT_TRUE(roster.owner() == decoded.owner());
  TEST_ASSERT_EQUAL(2, decoded.tenantCount());
  for (size_t i = 0; i < 2; ++i) {
    TEST_ASSERT_TRUE(roster.tenant(i).device == decoded.tenant(i).device);
    TEST_ASSERT_EQUAL(roster.tenant(i).enabled, decoded.tenant(i).enabled);
  }
}

void test_starts_with_magic_and_version() {
  const uint8_t expected[] = {'N', 'H', 'R', 1};
  TEST_ASSERT_EQUAL_UINT8_ARRAY(expected, encode(roster).data(), sizeof(expected));
}

void test_refuses_to_encode_a_blank_roster() {
  uint8_t bytes[kMaxEncodedRosterBytes];
  TEST_ASSERT_EQUAL(0, encodeRoster(Roster(), bytes, sizeof(bytes)));
}

void test_refuses_a_small_buffer() {
  std::vector<uint8_t> bytes = encode(roster);
  TEST_ASSERT_EQUAL(0, encodeRoster(roster, bytes.data(), bytes.size() - 1));
}

void test_largest_roster_fills_the_declared_maximum() {
  Roster largest;
  largest.provision(testing::largestDevice(1));
  for (uint8_t i = 0; i < kMaxTenants; ++i) largest.grant(kOwner, testing::largestDevice(10 + i));
  const std::vector<uint8_t> bytes = encode(largest);
  TEST_ASSERT_EQUAL(kMaxEncodedRosterBytes, bytes.size());
  TEST_ASSERT_TRUE(decode(bytes));
}

void test_rejects_every_truncation() {
  const std::vector<uint8_t> bytes = encode(roster);
  for (size_t size = 0; size < bytes.size(); ++size) {
    TEST_ASSERT_FALSE(decodeRoster(bytes.data(), size, decoded));
    TEST_ASSERT_FALSE(decoded.provisioned());
  }
}

void test_rejects_trailing_bytes() {
  std::vector<uint8_t> bytes = encode(roster);
  bytes.push_back(0);
  TEST_ASSERT_FALSE(decode(bytes));
}

void test_rejects_wrong_magic_or_version() {
  std::vector<uint8_t> bytes = encode(roster);
  bytes[0] = 'X';
  TEST_ASSERT_FALSE(decode(bytes));
  bytes = encode(roster);
  bytes[3] = 2;
  TEST_ASSERT_FALSE(decode(bytes));
}

void test_rejects_too_many_tenants() {
  std::vector<uint8_t> bytes = encode(roster);
  bytes[kTenantCountOffset] = kMaxTenants + 1;
  TEST_ASSERT_FALSE(decode(bytes));
}

void test_rejects_an_enabled_flag_other_than_0_or_1() {
  std::vector<uint8_t> bytes = encode(roster);
  bytes.back() = 2;
  TEST_ASSERT_FALSE(decode(bytes));
}

void test_rejects_a_duplicate_tenant() {
  Roster twins;
  twins.provision(device(1, "Owner"));
  twins.grant(kOwner, device(2, "Twin"));
  twins.grant(kOwner, device(3, "Twin"));
  std::vector<uint8_t> bytes = encode(twins);
  const size_t tenantBytes = (bytes.size() - kFirstTenantOffset) / 2;
  memset(&bytes[kFirstTenantOffset + tenantBytes], 2, 32);
  TEST_ASSERT_FALSE(decode(bytes));
}

void test_rejects_a_tenant_with_the_owner_id() {
  std::vector<uint8_t> bytes = encode(roster);
  memset(&bytes[kFirstTenantOffset], 1, 32);
  TEST_ASSERT_FALSE(decode(bytes));
}

void test_rejects_an_invalid_label() {
  std::vector<uint8_t> bytes = encode(roster);
  bytes[kOwnerLabelOffset] = ' ';
  TEST_ASSERT_FALSE(decode(bytes));
  bytes = encode(roster);
  bytes[kOwnerLabelOffset] = 0;
  TEST_ASSERT_FALSE(decode(bytes));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_round_trip_keeps_every_field);
  RUN_TEST(test_starts_with_magic_and_version);
  RUN_TEST(test_refuses_to_encode_a_blank_roster);
  RUN_TEST(test_refuses_a_small_buffer);
  RUN_TEST(test_largest_roster_fills_the_declared_maximum);
  RUN_TEST(test_rejects_every_truncation);
  RUN_TEST(test_rejects_trailing_bytes);
  RUN_TEST(test_rejects_wrong_magic_or_version);
  RUN_TEST(test_rejects_too_many_tenants);
  RUN_TEST(test_rejects_an_enabled_flag_other_than_0_or_1);
  RUN_TEST(test_rejects_a_duplicate_tenant);
  RUN_TEST(test_rejects_a_tenant_with_the_owner_id);
  RUN_TEST(test_rejects_an_invalid_label);
  return UNITY_END();
}
