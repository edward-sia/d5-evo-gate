// Native persistence tests use synthetic IDs and opaque public certificate
// bytes. The transport validates actual certificates before passing them in.
#include <access_registry.h>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <map>
#include <openssl/sha.h>
#include <vector>

using namespace access_v2;

namespace {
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

Id id(uint8_t n) { return Id{n}; }
RequestId req(uint8_t n) { return RequestId{n}; }

Device phone(uint8_t n) {
  Device value{};
  value.id = id(n);
  value.der[0] = n;
  value.derSize = 1;
  strcpy(value.label, "Shared label");
  strcpy(value.unit, "Unit 1");
  return value;
}

void setup(Registry& registry, Legacy legacy = Legacy::Disabled) {
  assert(registry.load(id(90)) == Status::Storage);
  assert(registry.canProvision());
  auto result = registry.provision(id(90), phone(1), id(80), legacy);
  assert(result.status == Status::Ok && result.revision == 1);
  assert(!registry.canProvision() && registry.role(id(1)) == Role::Owner);
}

void firstBootAndValidation() {
  FakeStore storage;
  Registry registry(storage);
  assert(!registry.canProvision() && !registry.state());
  assert(registry.provision(id(90), phone(1), id(80)).status != Status::Ok);
  storage.occupied = true;
  assert(registry.load(id(90)) == Status::Storage && !registry.canProvision());
  storage.occupied = false;
  assert(registry.load(id(90)) == Status::Storage && registry.canProvision());
  assert(registry.provision(id(91), phone(1), id(80)).status != Status::Ok);
  assert(registry.provision(id(90), phone(1), {}).status == Status::Invalid);
  assert(registry.provision(id(90), phone(1), id(80), Legacy::Retired).status == Status::Invalid);
  setup(registry);
  assert(registry.state()->legacy == Legacy::Disabled);
  assert(registry.provision(id(90), phone(2), id(81)).status != Status::Ok);
  assert(registry.grant(id(1), {}, 1, phone(2)).status == Status::Invalid);
  Device invalid = phone(2);
  invalid.derSize = kMaxDer + 1;
  assert(registry.grant(id(1), req(1), 1, invalid).status == Status::Invalid);
  invalid = phone(2);
  memset(invalid.label, 'a', sizeof(invalid.label));
  assert(registry.grant(id(1), req(1), 1, invalid).status == Status::Invalid);
  for (auto bad : {"", " leading", "trailing ", "a\xe2\x80\xaeZ", "a\xe2\x81\xa6", "\xc0\xaf", "\xed\xa0\x80", "\xf4\x90\x80\x80", "a\n", "\xc2\x80", "\xf0\x9f"}) {
    strcpy(invalid.label, bad);
    assert(registry.grant(id(1), req(1), 1, invalid).status == Status::Invalid);
  }
  assert(registry.grant(id(1), req(1), 1, phone(1)).status == Status::Conflict);
  assert(registry.state()->revision == 1);
  assert(registry.load(id(91)) == Status::Storage && !registry.canProvision());
  assert(!registry.state() && registry.role(id(1)) == Role::None);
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
  assert(registry.grant(id(2), req(1), 1, tenant).status == Status::Denied);
  assert(registry.grant(id(1), req(1), 1, tenant).status == Status::Ok);
  int writes = storage.writes;
  Registry boot(storage);
  assert(boot.load(id(90)) == Status::Ok);
  assert(boot.role(tenant.id) == Role::Tenant);
  assert(!strcmp(boot.device(tenant.id)->label, tenant.label));
  assert(!boot.device(tenant.id)->unit[0]);
  assert(boot.grant(id(1), req(1), 1, tenant).revision == 2);
  assert(boot.grant(id(1), req(1), 1, sameLabel).status == Status::Conflict);
  assert(boot.revoke(id(1), req(1), 2, tenant.id).status == Status::Conflict);
  assert(boot.grant(id(1), req(2), 1, sameLabel).status == Status::Stale);
  assert(boot.grant(id(1), req(2), 2, tenant).status == Status::Conflict);
  assert(boot.grant(tenant.id, req(2), 2, sameLabel).status == Status::Denied);
  assert(boot.retireLegacy(tenant.id, req(2), 2).status == Status::Denied);
  assert(storage.writes == writes);
  assert(boot.grant(id(1), req(2), 2, sameLabel).status == Status::Ok);
  assert(boot.revoke(id(1), req(3), 3, boot.state()->tenants[0].id).status == Status::Ok);
  assert(boot.role(tenant.id) == Role::None && !boot.isRevoked(tenant.id));
  assert(boot.role(sameLabel.id) == Role::Tenant);
  assert(boot.retireLegacy(id(1), req(4), 4).status == Status::Ok);
  assert(boot.load(id(90)) == Status::Ok);
  assert(boot.state()->legacy == Legacy::Retired && boot.state()->revision == 5);
  assert(boot.revoke(id(1), req(3), 3, tenant.id).revision == 4);
  assert(boot.grant(id(1), req(1), 1, tenant).revision == 2);
  assert(!boot.device(tenant.id));
  assert(boot.grant(id(1), req(5), 5, tenant).status == Status::Ok);
  assert(boot.revoke(id(1), req(3), 3, tenant.id).revision == 4);
  assert(boot.role(tenant.id) == Role::Tenant && boot.state()->revokedCount == 0);
}

void temporaryLegacy() {
  FakeStore storage;
  Registry r(storage);
  assert(!r.legacyActive(true));
  setup(r);
  assert(!r.legacyActive(true));
  assert(r.grant(id(1), req(1), 1, phone(2)).status == Status::Ok);
  int writes = storage.writes;
  assert(r.setLegacy(id(2), req(2), 2, true, true).status == Status::Denied);
  assert(r.setLegacy(id(1), req(2), 2, true, false).status == Status::Denied);
  assert(r.setLegacy(id(1), req(2), 2, false, false).status == Status::Denied);
  assert(r.setLegacy(id(1), req(2), 1, true, true).status == Status::Stale);
  assert(r.setLegacy(id(1), {}, 2, true, true).status == Status::Invalid);
  assert(r.setLegacy(id(1), req(2), 2, false, true).revision == 2);
  assert(!r.legacyActive(true) && storage.writes == writes);
  const uint64_t tenantToken = r.pedToken(id(2));
  assert(r.setLegacy(id(1), req(3), 2, true, true).status == Status::Ok);
  assert(r.load(id(90)) == Status::Ok && r.legacyActive(true) && !r.legacyActive(false));
  writes = storage.writes;
  assert(r.setLegacy(id(1), req(3), 2, false, true).status == Status::Conflict);
  assert(r.setLegacy(id(1), req(3), 2, true, false).status == Status::Denied);
  assert(r.setLegacy(id(1), req(4), 3, true, true).revision == 3);
  assert(storage.writes == writes && r.state()->receiptCount == 2);
  assert(r.setLegacy(id(1), req(5), 3, false, true).status == Status::Ok);
  assert(r.load(id(90)) == Status::Ok && r.state()->legacy == Legacy::Disabled);
  writes = storage.writes;
  auto historical = r.setLegacy(id(1), req(3), 2, true, true);
  assert(historical.status == Status::Ok && historical.revision == 3);
  assert(r.setLegacy(id(1), req(4), 3, true, true).status == Status::Stale);
  assert(!r.legacyActive(true) && r.state()->revision == 4 && storage.writes == writes);
  assert(r.setLegacy(id(1), req(6), 4, true, true).status == Status::Ok);
  assert(r.recover(id(80), req(7), 5, phone(3), id(81)).status == Status::Ok);
  assert(r.load(id(90)) == Status::Ok && r.legacyActive(true));
  assert(r.setLegacy(id(1), req(8), 6, false, true).status == Status::Denied);
  assert(r.retireLegacy(id(3), req(9), 6).status == Status::Ok);
  assert(r.load(id(90)) == Status::Ok && !r.legacyActive(true));
  writes = storage.writes;
  assert(r.setLegacy(id(3), req(10), 7, true, true).status == Status::Denied);
  assert(r.setLegacy(id(3), req(11), 7, false, true).status == Status::Denied);
  assert(r.state()->legacy == Legacy::Retired && storage.writes == writes);
  assert(r.pedToken(id(2)) == tenantToken);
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
        assert(registry.load(id(90)) == Status::Ok);
        storage.writes = 0;
        if (fault == 0) storage.failBefore = boundary;
        if (fault == 1) storage.failAfter = boundary;
        if (fault == 2) storage.readFault = boundary;
        assert(registry.setLegacy(id(1), req(1), 1, turningOn, true).status == Status::Storage);
        assert(!registry.legacyActive(true) && !registry.state());
        storage.readFault = 0;
        Registry boot(storage);
        const auto loaded = boot.load(id(90));
        if (fault == 0 && boundary == 1) {
          assert(loaded == Status::Ok && boot.legacyActive(true) == !turningOn);
        } else if (fault != 0 && boundary == 3) {
          assert(loaded == Status::Ok && boot.legacyActive(true) == turningOn);
          const int writes = storage.writes;
          assert(boot.setLegacy(id(1), req(1), 1, turningOn, true).revision == 2);
          assert(storage.writes == writes);
        } else {
          assert(loaded == Status::Storage && !boot.legacyActive(true) && !boot.canProvision());
        }
      }
    }
  }
}

void ownerRotation() {
  FakeStore storage;
  Registry registry(storage);
  setup(registry, Legacy::Grace);
  assert(registry.grant(id(1), req(1), 1, phone(2)).status == Status::Ok);
  assert(registry.retireLegacy(id(1), req(2), 2).status == Status::Ok);
  assert(registry.replaceOwner(id(2), req(3), 3, phone(3), id(81)).status == Status::Denied);
  assert(registry.replaceOwner(id(1), req(3), 3, phone(2), id(81)).status == Status::Conflict);
  assert(registry.replaceOwner(id(1), req(3), 3, phone(3), id(80)).status == Status::Invalid);
  assert(registry.replaceOwner(registry.state()->owner.id, req(3), 3, phone(3), id(81)).status == Status::Ok);
  assert(registry.role(id(1)) == Role::None && registry.isRevoked(id(1)));
  assert(registry.role(id(3)) == Role::Owner);
  assert(registry.recover(id(80), req(4), 4, phone(4), id(82)).status == Status::Denied);
  assert(registry.recover(id(81), req(4), 4, phone(1), id(82)).status == Status::Revoked);
  assert(registry.recover(id(81), req(4), 4, phone(4), id(82)).status == Status::Ok);
  assert(registry.load(id(90)) == Status::Ok);
  assert(registry.role(id(4)) == Role::Owner && registry.role(id(2)) == Role::Tenant);
  assert(registry.isRevoked(id(1)) && registry.isRevoked(id(3)));
  assert(registry.state()->legacy == Legacy::Retired);
  assert(registry.recover(id(81), req(5), 5, phone(5), id(83)).status == Status::Denied);
}

void damageAndPowerLoss() {
  FakeStore initial;
  Registry seed(initial);
  setup(seed, Legacy::Grace);
  assert(seed.grant(id(1), req(1), 1, phone(2)).status == Status::Ok);
  for (Record key : {Record::Primary, Record::Mirror, Record::Seal,
                     Record::PedPrimary, Record::PedMirror, Record::PedSeal}) {
    for (int damage = 0; damage < 4; ++damage) {
      FakeStore storage = initial;
      if (damage == 0) storage.records.erase(key);
      if (damage == 1) storage.records[key][0] ^= 1;
      if (damage == 2) storage.records[key].pop_back();
      if (damage == 3) storage.records[key].push_back(0);
      Registry broken(storage);
      assert(broken.load(id(90)) == Status::Storage && !broken.canProvision());
      assert(broken.role(id(2)) == Role::None);
    }
  }
  for (int operation = 0; operation < 5; ++operation) {
    for (int boundary = 1; boundary <= 3; ++boundary) {
      for (int fault = 0; fault < 3; ++fault) {
        FakeStore storage = initial;
        Registry registry(storage);
        assert(registry.load(id(90)) == Status::Ok);
        storage.writes = 0;
        if (fault == 0) storage.failBefore = boundary;
        if (fault == 1) storage.failAfter = boundary;
        if (fault == 2) storage.readFault = boundary;
        Result result = operation == 0 ? registry.revoke(id(1), req(2), 2, id(2))
                      : operation == 1 ? registry.retireLegacy(id(1), req(2), 2)
                      : operation == 2 ? registry.recover(id(80), req(2), 2, phone(3), id(81))
                      : operation == 3 ? registry.setEnabled(id(1), req(2), 2, id(2), false)
                                       : registry.grant(id(1), req(2), 2, phone(3));
        assert(result.status == Status::Storage);
        assert(!registry.state() && !registry.canProvision());
        storage.readFault = 0;
        Registry reboot(storage);
        auto loaded = reboot.load(id(90));
        if (fault == 0 && boundary == 1) {
          assert(loaded == Status::Ok && reboot.state()->revision == 2);
        } else if (fault != 0 && boundary == 3) {
          assert(loaded == Status::Ok && reboot.state()->revision == 3);
          if (operation == 0) assert(!reboot.device(id(2)) && !reboot.isRevoked(id(2)));
          if (operation == 3) assert(reboot.role(id(2)) == Role::Disabled);
          if (operation == 4) assert(reboot.role(id(3)) == Role::Tenant);
          if (operation == 1) assert(reboot.state()->legacy == Legacy::Retired);
          if (operation == 2) assert(reboot.role(id(3)) == Role::Owner && reboot.isRevoked(id(1)));
        } else {
          assert(loaded == Status::Storage && !reboot.canProvision());
        }
      }
    }
  }
}

void enableReadFailures() {
  FakeStore initial;
  Registry seed(initial);
  setup(seed);
  assert(seed.grant(id(1), req(1), 1, phone(2)).status == Status::Ok);
  assert(seed.setEnabled(id(1), req(2), 2, id(2), false).status == Status::Ok);
  // Primary, mirror, seal and final readback of both copies.
  for (int read = 1; read <= 5; ++read) {
    FakeStore storage = initial;
    Registry registry(storage);
    assert(registry.load(id(90)) == Status::Ok);
    storage.reads = 0;
    storage.failRead = read;
    assert(registry.setEnabled(id(1), req(3), 3, id(2), true).status == Status::Storage);
    assert(!registry.state() && !registry.canProvision() && !registry.pedToken(id(2)));
    storage.failRead = 0;
    Registry reboot(storage);
    if (read < 3) {
      assert(reboot.load(id(90)) == Status::Storage && !reboot.canProvision());
    } else {
      // The seal reached storage before the reply was lost.
      assert(reboot.load(id(90)) == Status::Ok && reboot.role(id(2)) == Role::Tenant);
      int writes = storage.writes;
      assert(reboot.setEnabled(id(1), req(3), 3, id(2), true).revision == 4);
      assert(storage.writes == writes);
    }
  }
}

void staleSnapshotAndReceiptWindow() {
  FakeStore storage;
  Registry registry(storage);
  setup(registry, Legacy::Grace);
  assert(registry.grant(id(1), req(1), 1, phone(2)).status == Status::Ok);
  const FakeStore before = storage;
  assert(registry.revoke(id(1), req(2), 2, id(2)).status == Status::Ok);
  assert(registry.retireLegacy(id(1), req(3), 3).status == Status::Ok);
  for (unsigned mask = 1; mask < 7; ++mask) {
    FakeStore damaged = storage;
    if (mask & 1) damaged.records[Record::Primary] = before.records.at(Record::Primary);
    if (mask & 2) damaged.records[Record::Mirror] = before.records.at(Record::Mirror);
    if (mask & 4) damaged.records[Record::Seal] = before.records.at(Record::Seal);
    Registry reboot(damaged);
    assert(reboot.load(id(90)) == Status::Storage && !reboot.canProvision());
    assert(reboot.role(id(2)) == Role::None);
  }
  for (uint8_t i = 0; i < kMaxReceipts; ++i) {
    Device tenant = phone(10 + i);
    assert(registry.grant(id(1), req(10 + i), registry.state()->revision, tenant).status == Status::Ok);
  }
  assert(registry.load(id(90)) == Status::Ok);
  assert(registry.grant(id(1), req(1), 1, phone(2)).status == Status::Stale);
  assert(registry.role(id(2)) == Role::None && registry.state()->legacy == Legacy::Retired);
}

void interruptedProvisioning() {
  for (int boundary = 1; boundary <= 6; ++boundary) {
    FakeStore storage;
    Registry registry(storage);
    assert(registry.load(id(90)) == Status::Storage && registry.canProvision());
    storage.failAfter = boundary;
    assert(registry.provision(id(90), phone(1), id(80)).status == Status::Storage);
    assert(!registry.state());
    Registry reboot(storage);
    Status status = reboot.load(id(90));
    assert(!reboot.canProvision());
    if (boundary == 6) {
      assert(status == Status::Ok && reboot.role(id(1)) == Role::Owner);
    } else {
      assert(status == Status::Storage && reboot.role(id(1)) == Role::None);
    }
  }
}

constexpr uint64_t token(Revision generation, uint32_t counter = 1) {
  return (uint64_t(generation) << 32) | counter;
}

void put32(std::vector<uint8_t>& bytes, size_t offset, uint32_t value) {
  for (unsigned i = 0; i < 4; ++i) bytes.at(offset + i) = uint8_t(value >> (24 - i * 8));
}

// Exercise validation separately from checksums, including migrated stores.
void reseal(FakeStore& storage, bool movement = false) {
  const auto& primary = storage.records.at(movement ? Record::PedPrimary : Record::Primary);
  storage.records.at(movement ? Record::PedMirror : Record::Mirror) = primary;
  auto& seal = storage.records.at(movement ? Record::PedSeal : Record::Seal);
  assert(SHA256(primary.data(), primary.size(), seal.data()));
}

void legacyRevisionLimit() {
  for (auto legacy : {Legacy::Grace, Legacy::Disabled}) {
    FakeStore storage;
    Registry r(storage);
    setup(r, legacy);
    auto& authority = storage.records.at(Record::Primary);
    put32(authority, 36, UINT32_MAX - 1);
    reseal(storage);
    assert(r.load(id(90)) == Status::Ok);
    if (legacy == Legacy::Grace) {
      assert(r.legacyActive(true) && !r.canRotateOwner());
      assert(r.grant(id(1), req(1), UINT32_MAX - 1, phone(2)).status == Status::Full);
      assert(r.setLegacy(id(1), req(2), UINT32_MAX - 1, false, true).status == Status::Ok);
      assert(r.load(id(90)) == Status::Ok && !r.legacyActive(true));
      assert(r.state()->legacy == Legacy::Disabled);
    } else {
      assert(r.setLegacy(id(1), req(1), UINT32_MAX - 1, true, true).status == Status::Full);
      assert(!r.legacyActive(true));
    }
  }
  FakeStore old;
  Registry r(old);
  setup(r, Legacy::Grace);
  put32(old.records.at(Record::Primary), 36, UINT32_MAX);
  reseal(old);
  assert(r.load(id(90)) == Status::Ok && !r.legacyActive(true) && !r.canSetLegacy(true));
}

void schemaAndExhaustion() {
  FakeStore initial;
  Registry r(initial);
  setup(r);
  assert(r.grant(id(1), req(1), 1, phone(2)).status == Status::Ok);
  const size_t firstFlag = 4 + 32 + 4 + 1 + 32 + 32 + 2 + 1 + 1 + strlen("Shared label") + 1 + strlen("Unit 1");
  const size_t secondFlag = firstFlag + 1 + 4 + 1 + 32 + 2 + 1 + 1 + strlen("Shared label") + 1 + strlen("Unit 1");
  for (int fault = 0; fault < 8; ++fault) {
    FakeStore broken = initial;
    auto& blob = broken.records.at(Record::Primary);
    if (fault == 0) blob.at(3) = 1; // Old versions require explicit migration.
    if (fault == 1) blob.at(firstFlag) = 0;
    if (fault == 2) blob.at(secondFlag) = 2;
    if (fault == 3) put32(blob, secondFlag + 1, 0);
    if (fault == 4) put32(blob, secondFlag + 1, 1);
    if (fault == 5) put32(blob, secondFlag + 1, 3);
    if (fault == 6) blob.at(secondFlag + 5) = 33;
    if (fault == 7) blob.at(secondFlag + 6) = 9;
    reseal(broken);
    Registry boot(broken);
    assert(boot.load(id(90)) == Status::Storage && !boot.canProvision());
  }
  assert(r.acceptPed(id(1), req(1), token(1)).status == Status::Ok);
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
    assert(boot.load(id(90)) == Status::Storage && !boot.canProvision());
  }
  auto& ledger = initial.records.at(Record::PedPrimary);
  put32(ledger, 40, UINT32_MAX - 2);
  reseal(initial, true);
  assert(r.load(id(90)) == Status::Ok);
  assert(r.acceptPed(id(1), req(2), token(1, UINT32_MAX - 1)).status == Status::Ok);
  assert(r.load(id(90)) == Status::Ok);
  assert(r.pedToken(id(1)) == token(1, UINT32_MAX));
  int writes = initial.writes;
  assert(r.acceptPed(id(1), req(3), token(1, UINT32_MAX)).status == Status::Full);
  assert(initial.writes == writes);
  auto& authority = initial.records.at(Record::Primary);
  put32(authority, 36, UINT32_MAX - 1);
  authority.resize(secondFlag + 7);
  authority.back() = 0; // No receipt retained across migration.
  reseal(initial);
  assert(r.load(id(90)) == Status::Ok);
  assert(r.setEnabled(id(1), req(4), UINT32_MAX - 1, id(2), false).status == Status::Ok);
  assert(r.load(id(90)) == Status::Ok);
  writes = initial.writes;
  assert(r.setEnabled(id(1), req(5), UINT32_MAX, id(2), true).status == Status::Full);
  assert(!r.canRotateOwner() && initial.writes == writes && r.role(id(2)) == Role::Disabled);
}

void movement() {
  FakeStore storage;
  Registry registry(storage);
  setup(registry);
  assert(registry.pedToken(id(2)) == 0);
  assert(registry.acceptPed(id(2), req(1), token(1)).status == Status::Denied);
  assert(registry.acceptPed(id(1), {}, token(1)).status == Status::Invalid);
  assert(registry.grant(id(1), req(1), 1, phone(2)).status == Status::Ok);
  assert(registry.pedToken(id(1)) == token(1));
  assert(registry.acceptPed(id(1), req(1), token(1)).status == Status::Ok);
  for (uint8_t i = 1; i <= 20; ++i) {
    assert(registry.pedToken(id(2)) == token(2, i));
    auto result = registry.acceptPed(id(2), req(i), token(2, i));
    assert(result.status == Status::Ok && result.revision == 2);
  }
  int writes = storage.writes;
  assert(registry.load(id(90)) == Status::Ok);
  for (uint8_t i = 1; i <= 20; ++i)
    assert(registry.acceptPed(id(2), req(i), token(2, i)).status == Status::Conflict);
  assert(registry.acceptPed(id(2), req(20), token(2, 21)).status == Status::Conflict);
  assert(registry.acceptPed(id(2), req(21), token(2, 22)).status == Status::Conflict);
  assert(registry.acceptPed(id(2), req(21), token(1, 2)).status == Status::Conflict);
  assert(storage.writes == writes);
  assert(registry.pedToken(id(1)) == token(1, 2));
  assert(registry.acceptPed(id(2), req(21), token(2, 21)).status == Status::Ok);
}

void lifecycle() {
  FakeStore storage;
  Registry r(storage);
  setup(r);
  auto tenant = phone(2);
  tenant.enabled = false;
  tenant.generation = 99;
  assert(r.grant(id(1), req(1), 1, tenant).status == Status::Ok);
  assert(r.device(id(2))->enabled && r.device(id(2))->generation == 2);
  assert(r.setEnabled(id(2), req(2), 2, id(2), false).status == Status::Denied);
  assert(r.setEnabled(id(1), req(2), 2, id(1), false).status == Status::Invalid);
  assert(r.setEnabled(id(1), req(2), 2, id(2), false).status == Status::Ok);
  assert(r.load(id(90)) == Status::Ok);
  assert(r.role(id(2)) == Role::Disabled && !r.device(id(2))->enabled);
  assert(r.device(id(2))->generation == 3 && !r.pedToken(id(2)));
  int writes = storage.writes;
  assert(r.setEnabled(id(1), req(2), 2, id(2), false).revision == 3);
  assert(r.setEnabled(id(1), req(2), 2, id(2), true).status == Status::Conflict);
  assert(r.setEnabled(id(1), req(3), 2, id(2), false).status == Status::Stale);
  assert(r.setEnabled(id(1), req(3), 3, id(2), false).status == Status::Ok);
  assert(r.setEnabled(id(2), req(4), 3, id(2), true).status == Status::Denied);
  assert(r.grant(id(1), req(5), 3, tenant).status == Status::Conflict);
  assert(r.acceptPed(id(2), req(5), token(2)).status == Status::Denied);
  assert(storage.writes == writes && r.state()->revision == 3);
  assert(r.setEnabled(id(1), req(4), 3, id(2), true).status == Status::Ok);
  assert(r.setEnabled(id(1), req(3), 3, id(2), false).status == Status::Stale);
  assert(r.acceptPed(id(2), req(6), token(2)).status == Status::Conflict);
  assert(r.acceptPed(id(2), req(6), token(4)).status == Status::Ok);
  assert(r.revoke(id(1), req(7), 4, id(2)).status == Status::Ok);
  assert(r.load(id(90)) == Status::Ok && !r.device(id(2)));
  assert(r.state()->tenantCount == 0 && r.state()->revokedCount == 0);
  assert(r.grant(id(1), req(8), 5, tenant).status == Status::Ok);
  assert(r.load(id(90)) == Status::Ok && r.pedToken(id(2)) == token(6));
  assert(r.acceptPed(id(2), req(7), token(4, 2)).status == Status::Conflict);
  assert(r.acceptPed(id(2), req(8), token(6)).status == Status::Ok);
}

void failedMovementNeverAuthorizes() {
  FakeStore initial;
  Registry seed(initial);
  setup(seed);
  for (int boundary = 1; boundary <= 3; ++boundary) {
    for (int fault = 0; fault < 3; ++fault) {
      FakeStore storage = initial;
      Registry registry(storage);
      assert(registry.load(id(90)) == Status::Ok);
      storage.writes = 0;
      if (fault == 0) storage.failBefore = boundary;
      if (fault == 1) storage.failAfter = boundary;
      if (fault == 2) storage.readFault = boundary;
      assert(registry.acceptPed(id(1), req(1), token(1)).status == Status::Storage);
      assert(registry.role(id(1)) == Role::None);
      storage.readFault = 0;
      Registry reboot(storage);
      Status loaded = reboot.load(id(90));
      if (fault == 0 && boundary == 1) {
        assert(loaded == Status::Ok); // Nothing was written and no pulse was authorized.
      } else if (fault != 0 && boundary == 3) {
        assert(loaded == Status::Ok);
        assert(reboot.acceptPed(id(1), req(1), token(1)).status == Status::Conflict);
      } else {
        assert(loaded == Status::Storage && !reboot.canProvision());
      }
    }
  }
}

void finalReadback() {
  for (bool ped : {false, true}) {
    FakeStore storage;
    Registry registry(storage);
    setup(registry);
    storage.damagePrimaryAtSeal = true;
    const auto result = ped ? registry.acceptPed(id(1), req(1), token(1))
                            : registry.grant(id(1), req(1), 1, phone(2));
    assert(result.status == Status::Storage && !registry.state());
  }
}

void reserveRecovery() {
  FakeStore storage;
  Registry registry(storage);
  setup(registry);
  for (uint8_t i = 0; i < kMaxRevoked - 1; ++i) {
    assert(registry.replaceOwner(registry.state()->owner.id, req(i + 1), registry.state()->revision,
                                 phone(20 + i), id(100 + i)).status == Status::Ok);
  }
  auto current = registry.state()->revision;
  auto actor = registry.state()->owner.id;
  assert(registry.replaceOwner(actor, req(39), current, phone(71), id(150)).status == Status::Full);
  assert(registry.grant(actor, req(40), current, phone(70)).status == Status::Ok);
  assert(registry.canRotateOwner());
  assert(registry.recover(id(130), req(41), current + 1, phone(71), id(150)).status == Status::Ok);
  assert(registry.load(id(90)) == Status::Ok);
  assert(!registry.canRotateOwner());
  assert(registry.recover(id(150), req(42), current + 2, phone(72), id(151)).status == Status::Full);
  assert(registry.grant(id(71), req(43), current + 2, phone(1)).status == Status::Revoked);
  assert(registry.revoke(id(71), req(44), current + 2, id(70)).status == Status::Ok);
  assert(registry.grant(id(71), req(45), current + 3, phone(70)).status == Status::Ok);
  assert(registry.load(id(90)) == Status::Ok && !registry.canRotateOwner());
}

Device largest(uint8_t n) {
  Device d = phone(n);
  d.derSize = kMaxDer;
  memset(d.label, 'x', kMaxLabel);
  memset(d.unit, 'y', kMaxUnit);
  return d;
}

void capacity() {
  static_assert(kMaxTenants == 16);
  FakeStore storage;
  Registry r(storage);
  assert(r.load(id(90)) == Status::Storage);
  assert(r.provision(id(90), largest(1), id(80)).status == Status::Ok);
  auto revision = [&] { return r.state()->revision; };
  for (uint8_t i = 0; i < 16; ++i) {
    assert(r.grant(id(1), req(i + 1), revision(), largest(i + 2)).status == Status::Ok);
    assert(r.acceptPed(id(i + 2), req(1), r.pedToken(id(i + 2))).status == Status::Ok);
  }
  assert(r.acceptPed(id(1), req(1), token(1)).status == Status::Ok);
  // Delete a middle record when every ledger slot is occupied. A different
  // phone moved by compaction must retain its high-water mark across reboot.
  assert(r.revoke(id(1), req(100), revision(), id(7)).status == Status::Ok);
  assert(r.grant(id(1), req(101), revision(), largest(7)).status == Status::Ok);
  assert(r.acceptPed(id(7), req(2), token(7)).status == Status::Conflict);
  assert(r.acceptPed(id(7), req(2), r.pedToken(id(7))).status == Status::Ok);
  assert(r.load(id(90)) == Status::Ok);
  assert(r.pedToken(id(8)) == token(8, 2));
  assert(r.acceptPed(id(8), req(1), token(8)).status == Status::Conflict);
  assert(r.grant(id(1), req(17), revision(), phone(18)).status == Status::Full);
  for (uint8_t i = 0; i < 16; ++i)
    assert(r.setEnabled(id(1), req(18 + i), revision(), id(i + 2), false).status == Status::Ok);
  assert(r.grant(id(1), req(34), revision(), phone(18)).status == Status::Full);
  assert(r.setEnabled(id(1), req(35), revision(), id(2), true).status == Status::Ok);
  assert(r.revoke(id(1), req(36), revision(), id(3)).status == Status::Ok);
  assert(r.grant(id(1), req(37), revision(), largest(18)).status == Status::Ok);
  assert(r.acceptPed(id(18), req(1), r.pedToken(id(18))).status == Status::Ok);
  assert(r.recover(id(80), req(38), revision(), largest(19), id(81)).status == Status::Ok);
  assert(r.load(id(90)) == Status::Ok);
  assert(r.role(id(1)) == Role::None && r.role(id(19)) == Role::Owner);
  assert(r.role(id(2)) == Role::Tenant && r.role(id(18)) == Role::Tenant);
  for (uint8_t i = 4; i <= 17; ++i) assert(r.role(id(i)) == Role::Disabled);
  assert(r.state()->tenantCount == 16 && r.state()->revokedCount == 1);
  assert(r.acceptPed(id(19), req(1), r.pedToken(id(19))).status == Status::Ok);
  for (uint8_t i = 1; i < kMaxRevoked; ++i) {
    assert(r.recover(r.state()->recoveryVerifier, req(39 + i), revision(), largest(19 + i), id(81 + i)).status == Status::Ok);
  }
  assert(r.load(id(90)) == Status::Ok && !r.canRotateOwner());
  assert(storage.records.at(Record::Primary).size() == 16749);
  assert(storage.records.at(Record::PedPrimary).size() == 444);
}

void churn(bool changePhone) {
  FakeStore storage;
  Registry r(storage);
  setup(r);
  uint8_t key = 2;
  assert(r.grant(id(1), req(1), 1, largest(key)).status == Status::Ok);
  size_t full = 0;
  for (unsigned i = 0; i < 100; ++i) {
    auto rev = r.state()->revision;
    auto request = [](Revision value) {
      return RequestId{uint8_t(value >> 8), uint8_t(value)};
    };
    const uint64_t stale = r.pedToken(id(key));
    assert(r.acceptPed(id(key), req(1), stale).status == Status::Ok);
    assert(r.setEnabled(id(1), request(rev), rev, id(key), false).status == Status::Ok);
    assert(r.setEnabled(id(1), request(rev + 1), rev + 1, id(key), true).status == Status::Ok);
    assert(r.revoke(id(1), request(rev + 2), rev + 2, id(key)).status == Status::Ok);
    if (changePhone) ++key;
    assert(r.grant(id(1), request(rev + 3), rev + 3, largest(key)).status == Status::Ok);
    assert(r.load(id(90)) == Status::Ok && r.canRotateOwner());
    assert(r.acceptPed(id(key), req(2), stale).status == Status::Conflict);
    assert(r.state()->tenantCount == 1 && !r.state()->revokedCount);
    if (i < 2) continue;
    assert(r.state()->receiptCount == kMaxReceipts);
    size_t bytes = 0;
    for (const auto& record : storage.records) bytes += record.second.size();
    if (!full) full = bytes;
    assert(bytes == full && storage.records.size() == 6);
  }
  assert(r.grant(id(1), req(1), 1, largest(2)).status == Status::Stale);
}


}

int main() {
  firstBootAndValidation();
  grantAndRevoke();
  temporaryLegacy();
  interruptedLegacy();
  ownerRotation();
  damageAndPowerLoss();
  enableReadFailures();
  staleSnapshotAndReceiptWindow();
  interruptedProvisioning();
  legacyRevisionLimit();
  schemaAndExhaustion();
  movement();
  lifecycle();
  churn(false);
  churn(true);
  failedMovementNeverAuthorizes();
  finalReadback();
  reserveRecovery();
  capacity();
  printf("Registry tests passed. State bytes: %zu\n", sizeof(State));
}
