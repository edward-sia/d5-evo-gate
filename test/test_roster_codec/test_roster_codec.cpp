#include <unity.h>

#include <vector>

#include "../support/devices.h"
#include "roster_codec.h"

using namespace gate_access;
using testing::device;
using testing::id;

namespace {

const DeviceId kOwner = id(1);
Roster roster;
Roster decoded;

std::vector<uint8_t> encode(const Roster& r) {
  std::vector<uint8_t> bytes(encodedRosterSize(r));
  TEST_ASSERT_NOT_EQUAL(0, bytes.size());
  TEST_ASSERT_EQUAL(bytes.size(), encodeRoster(r, bytes.data(), bytes.size()));
  return bytes;
}

bool decode(const std::vector<uint8_t>& bytes) {
  return decodeRoster(bytes.data(), bytes.size(), decoded);
}

// Offset of the tenant count byte for a roster whose owner is device(1).
size_t tenantCountOffset() {
  const Device& owner = roster.owner();
  return 4 + 4 + 32 + 2 + owner.certificateSize + 1 + strlen(owner.label) + 1 + strlen(owner.unit);
}

}  // namespace

void setUp() {
  roster.clear();
  decoded.clear();
  roster.provision(device(1, "Owner"));
  roster.grant(kOwner, device(2, "Alice", "2B"));
  roster.grant(kOwner, device(3, "Bob"));
  roster.setEnabled(kOwner, id(3), false);
}

void tearDown() {}

void test_round_trip_keeps_every_field() {
  TEST_ASSERT_TRUE(decode(encode(roster)));
  TEST_ASSERT_EQUAL_UINT32(roster.revision(), decoded.revision());
  TEST_ASSERT_TRUE(sameDevice(roster.owner(), decoded.owner()));
  TEST_ASSERT_EQUAL(2, decoded.tenantCount());
  for (size_t i = 0; i < 2; ++i) {
    TEST_ASSERT_TRUE(sameDevice(roster.tenant(i).device, decoded.tenant(i).device));
    TEST_ASSERT_EQUAL(roster.tenant(i).enabled, decoded.tenant(i).enabled);
  }
}

void test_starts_with_magic_and_version() {
  const std::vector<uint8_t> bytes = encode(roster);
  const uint8_t expected[] = {'N', 'H', 'R', 1, 0, 0, 0, 4};
  TEST_ASSERT_EQUAL_UINT8_ARRAY(expected, bytes.data(), sizeof(expected));
}

void test_refuses_to_encode_a_blank_roster() {
  Roster blank;
  uint8_t bytes[16];
  TEST_ASSERT_EQUAL(0, encodedRosterSize(blank));
  TEST_ASSERT_EQUAL(0, encodeRoster(blank, bytes, sizeof(bytes)));
}

void test_refuses_a_small_buffer() {
  std::vector<uint8_t> bytes(encodedRosterSize(roster) - 1);
  TEST_ASSERT_EQUAL(0, encodeRoster(roster, bytes.data(), bytes.size()));
}

void test_largest_roster_fits_the_declared_maximum() {
  Roster largest;
  largest.provision(testing::largestDevice(1));
  for (uint8_t i = 0; i < kMaxTenants; ++i) {
    TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok),
                      static_cast<int>(largest.grant(kOwner, testing::largestDevice(10 + i)).status));
  }
  TEST_ASSERT_EQUAL(kEncodedRosterMaxBytes, encodedRosterSize(largest));
  TEST_ASSERT_TRUE(decode(encode(largest)));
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

void test_rejects_revision_zero() {
  std::vector<uint8_t> bytes = encode(roster);
  bytes[4] = bytes[5] = bytes[6] = bytes[7] = 0;
  TEST_ASSERT_FALSE(decode(bytes));
}

void test_rejects_too_many_tenants() {
  std::vector<uint8_t> bytes = encode(roster);
  bytes[tenantCountOffset()] = kMaxTenants + 1;
  TEST_ASSERT_FALSE(decode(bytes));
}

void test_rejects_an_enabled_flag_other_than_0_or_1() {
  std::vector<uint8_t> bytes = encode(roster);
  bytes.back() = 2;  // Last byte is the second tenant's enabled flag.
  TEST_ASSERT_FALSE(decode(bytes));
}

void test_rejects_a_duplicate_tenant() {
  Roster twice;
  twice.provision(device(1, "Owner"));
  twice.grant(kOwner, device(2, "Alice"));
  twice.grant(kOwner, device(3, "Alice"));
  std::vector<uint8_t> bytes = encode(twice);
  // Both tenants have the same encoded length. Overwrite the second ID.
  const size_t tenantBytes = (bytes.size() - tenantCountOffset() - 1) / 2;
  const size_t secondId = tenantCountOffset() + 1 + tenantBytes;
  memset(&bytes[secondId], 2, 32);
  TEST_ASSERT_FALSE(decode(bytes));
}

void test_rejects_a_tenant_with_the_owner_id() {
  std::vector<uint8_t> bytes = encode(roster);
  memset(&bytes[tenantCountOffset() + 1], 1, 32);
  TEST_ASSERT_FALSE(decode(bytes));
}

void test_rejects_an_invalid_label() {
  std::vector<uint8_t> bytes = encode(roster);
  const size_t ownerLabel = 4 + 4 + 32 + 2 + roster.owner().certificateSize + 1;
  bytes[ownerLabel] = ' ';  // Leading space.
  TEST_ASSERT_FALSE(decode(bytes));
  bytes = encode(roster);
  bytes[ownerLabel] = 0;  // Embedded NUL.
  TEST_ASSERT_FALSE(decode(bytes));
}

void test_roster_at_the_last_revision_refuses_changes() {
  std::vector<uint8_t> bytes = encode(roster);
  bytes[4] = bytes[5] = bytes[6] = bytes[7] = 0xff;
  TEST_ASSERT_TRUE(decode(bytes));
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Full),
                    static_cast<int>(decoded.grant(kOwner, device(9)).status));
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Full),
                    static_cast<int>(decoded.revoke(kOwner, id(2)).status));
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Full),
                    static_cast<int>(decoded.setEnabled(kOwner, id(3), true).status));
  TEST_ASSERT_TRUE(decoded.mayOpenPedestrian(id(2)));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_round_trip_keeps_every_field);
  RUN_TEST(test_starts_with_magic_and_version);
  RUN_TEST(test_refuses_to_encode_a_blank_roster);
  RUN_TEST(test_refuses_a_small_buffer);
  RUN_TEST(test_largest_roster_fits_the_declared_maximum);
  RUN_TEST(test_rejects_every_truncation);
  RUN_TEST(test_rejects_trailing_bytes);
  RUN_TEST(test_rejects_wrong_magic_or_version);
  RUN_TEST(test_rejects_revision_zero);
  RUN_TEST(test_rejects_too_many_tenants);
  RUN_TEST(test_rejects_an_enabled_flag_other_than_0_or_1);
  RUN_TEST(test_rejects_a_duplicate_tenant);
  RUN_TEST(test_rejects_a_tenant_with_the_owner_id);
  RUN_TEST(test_rejects_an_invalid_label);
  RUN_TEST(test_roster_at_the_last_revision_refuses_changes);
  return UNITY_END();
}
