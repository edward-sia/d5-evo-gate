#pragma once
#include <access_registry.h>
#include <unity.h>
#include <cstring>
#include <map>
#include <vector>

using namespace access_v2;

struct FakeStore final : Store {
  std::map<Record, std::vector<uint8_t>> records;
  int writes = 0;
  int failBefore = 0;
  int failAfter = 0;
  int readFault = 0;
  int reads = 0;
  int failRead = 0;
  bool occupied = false;
  bool damagePrimaryAtSeal = false;

  bool pristine() override { return !occupied && records.empty(); }
  Read read(Record record, uint8_t* bytes, size_t capacity, size_t& size) override {
    if (++reads == failRead || (readFault && writes == readFault)) return Read::Error;
    auto entry = records.find(record);
    if (entry == records.end()) return Read::Missing;
    size = entry->second.size();
    if (size > capacity) return Read::Error;
    memcpy(bytes, entry->second.data(), size);
    return Read::Found;
  }
  bool write(Record record, const uint8_t* bytes, size_t size) override {
    ++writes;
    if (writes == failBefore) return false;
    records[record] = std::vector<uint8_t>(bytes, bytes + size);
    if (damagePrimaryAtSeal && record == Record::Seal) records[Record::Primary][0] ^= 1;
    if (damagePrimaryAtSeal && record == Record::PedSeal) records[Record::PedPrimary][0] ^= 1;
    return writes != failAfter;
  }
};

inline Id id(uint8_t n) { return Id{n}; }
inline RequestId req(uint8_t n) { return RequestId{n}; }

inline Device phone(uint8_t n) {
  Device value{};
  value.id = id(n);
  value.der[0] = n;
  value.derSize = 1;
  strcpy(value.label, "Shared label");
  strcpy(value.unit, "Unit 1");
  return value;
}

inline void setup(Registry& registry, Legacy legacy = Legacy::Disabled) {
  TEST_ASSERT_TRUE(registry.load(id(90)) == Status::Storage);
  TEST_ASSERT_TRUE(registry.canProvision());
  auto result = registry.provision(id(90), phone(1), id(80), legacy);
  TEST_ASSERT_TRUE(result.status == Status::Ok && result.revision == 1);
  TEST_ASSERT_TRUE(!registry.canProvision() && registry.role(id(1)) == Role::Owner);
}

constexpr uint64_t token(Revision generation, uint32_t counter = 1) {
  return (uint64_t(generation) << 32) | counter;
}
