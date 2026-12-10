#include "session.h"
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <algorithm>
#include <cassert>
#include <cstring>
#include <vector>
#include "vectors.h"
#include <mbedtls/version.h>
#if MBEDTLS_VERSION_MAJOR == 4
#include <psa/crypto.h>
#endif

using namespace access_v2;

struct Memory : Store {
  std::vector<uint8_t> records[6];
  bool pristine() override {
    for (const auto& record : records) if (!record.empty()) return false;
    return true;
  }
  Read read(Record r, uint8_t* data, size_t cap, size_t& size) override {
    auto& record = records[static_cast<int>(r)];
    if (record.empty()) return Read::Missing;
    if (record.size() > cap) return Read::Error;
    size = record.size();
    memcpy(data, record.data(), size);
    return Read::Found;
  }
  bool write(Record r, const uint8_t* data, size_t size) override {
    records[static_cast<int>(r)].assign(data, data + size);
    return true;
  }
};

struct Counter : Output {
  bool available = true;
  bool configured = false;
  bool legacyConfigured() const override { return configured; }
  int count = 0;
  bool ready() override { return available; }
  bool pulse() override { ++count; return true; }
};

// The TypeScript harness stages a converted schema 1 roster with eight
// enrolled tenants, one deleted tenant and one retired owner.
static void capacityTrial() {
  Memory store;
  const char* names[] = {"primary", "mirror", "seal", "ped_primary", "ped_mirror", "ped_seal"};
  for (int i = 0; i < 6; ++i) {
    std::ifstream file(std::string("converted/") + names[i] + ".bin", std::ios::binary);
    assert(file);
    store.records[i].assign(std::istreambuf_iterator<char>(file), {});
  }
  Id gate{};
  std::copy_n(store.records[0].begin()+4, gate.size(), gate.begin());
  // Every incomplete mix of old and converted blobs must deny service.
  Memory old;
  for (int i = 0; i < 6; ++i) {
    std::ifstream file(std::string(names[i]) + ".bin", std::ios::binary);
    assert(file);
    old.records[i].assign(std::istreambuf_iterator<char>(file), {});
  }
  for (unsigned mask = 0; mask < 63; ++mask) {
    Memory interrupted = old;
    for (int i = 0; i < 6; ++i)
      if (mask & (1u << i)) interrupted.records[i] = store.records[i];
    Registry closed(interrupted);
    assert(closed.load(gate) == Status::Storage && !closed.canProvision() && !closed.state());
  }
  Registry registry(store);
  assert(registry.load(gate) == Status::Ok);
  assert(registry.state()->legacy == Legacy::Retired && registry.state()->revision == 29);
  assert(registry.state()->tenantCount == 8 && registry.state()->receiptCount == 0);
  Id retired;
  retired.fill(91);
  assert(registry.isRevoked(retired));
  auto phone = [](int i) {
    std::ifstream file(std::to_string(i)+".cer", std::ios::binary);
    uint8_t der[kMaxDer];
    assert(file.read(reinterpret_cast<char*>(der), sizeof(der)));
    Device d{};
    assert(decodeDevice(der, sizeof(der), d));
    memset(d.label, 'A', kMaxLabel);
    memset(d.unit, 'B', kMaxUnit);
    return d;
  };
  const Id owner = phone(0).id;
  assert(registry.role(owner) == Role::Owner);
  for (int i = 1; i <= 8; ++i) assert(registry.role(phone(i).id) == Role::Tenant);
  assert(registry.role(phone(9).id) == Role::None);
  for (uint8_t i = 9; i <= 16; ++i)
    assert(registry.grant(owner, RequestId{i}, registry.state()->revision, phone(i)).status == Status::Ok);
  Device replacement = phone(17);
  assert(registry.grant(owner, RequestId{17}, registry.state()->revision, replacement).status == Status::Full);
  assert(registry.load(gate) == Status::Ok);
  assert(registry.state()->tenantCount == 16);
  Setup setup;
  Counter output;
  uint8_t frame[sizeof(listRequest)], reply[responseLimit];
  memcpy(frame, listRequest, sizeof(frame));
  memcpy(frame+24, gate.data(), gate.size());
  for (uint8_t page = 0; page < 4; ++page) {
    frame[23] = page ? 37 : 0;
    frame[57] = page*4;
    const auto n = dispatch(registry,setup,output,gate,owner,0,frame,sizeof(frame),reply);
    assert(n == responseLimit && reply[24] == 0 && reply[37] == 4);
    assert(reply[35] == (page==3 ? 255 : 0) && reply[36] == (page==3 ? 255 : (page+1)*4));
    for (int row=0; row<4; ++row) {
      auto id = phone(1+page*4+row).id;
      assert(!memcmp(reply+38+row*111,id.data(),id.size()));
    }
  }
  assert(output.count == 0);
  std::filesystem::create_directory("full");
  std::ofstream csv("full/partition.csv");
  csv << "key,type,encoding,value\naccess,namespace,,\n";
  for (int i=0; i<6; ++i) {
    auto filename = std::string(names[i])+".bin";
    std::ofstream file("full/"+filename,std::ios::binary);
    file.write(reinterpret_cast<const char*>(store.records[i].data()),store.records[i].size());
    csv << names[i] << ",file,binary," << filename << "\n";
  }

  Authority authority(registry,output);
  mbedtls_x509_crt cert;
  mbedtls_x509_crt_init(&cert);
  std::ifstream gateFile("../.gate-local/v2/public/gate.der",std::ios::binary);
  std::vector<uint8_t> der(std::istreambuf_iterator<char>(gateFile), {});
  assert(mbedtls_x509_crt_parse_der(&cert,der.data(),der.size())==0);
  authority.load(cert);
  mbedtls_x509_crt_free(&cert);
  mbedtls_x509_crt_init(&cert);
  Id previous;
  previous.fill(55);
  assert(authority.setup.stage(registry, replacement, Id{7}, &previous, RequestId{16}, 0));
  authority.setup.cancel();
  assert(!authority.setup.pending(1) && registry.role(owner) == Role::Owner);
  assert(authority.setup.stage(registry, replacement, Id{7}, &previous, RequestId{17}, 0));
  assert(!authority.setup.pending(120000) && registry.role(owner) == Role::Owner);
  assert(registry.setEnabled(owner, RequestId{19}, registry.state()->revision, phone(16).id, false).status == Status::Ok);
  assert(authority.setup.stage(registry,replacement,Id{7},&previous,RequestId{18},0));
  assert(authority.trust(cert,1));
  unsigned count=0;
  for (auto* leaf=&cert; leaf; leaf=leaf->next) ++count;
  assert(count==18);
  mbedtls_x509_crt_free(&cert);
  assert(authority.setup.prove(registry,gate,replacement.id,2).status==Status::Ok);
  assert(registry.load(gate)==Status::Ok && registry.isRevoked(owner));
  assert(registry.role(replacement.id)==Role::Owner && registry.state()->tenantCount==16);
  assert(registry.role(phone(16).id) == Role::Disabled);
  mbedtls_x509_crt_init(&cert);
  assert(authority.trust(cert,3) && authority.select(cert.next));
  Id target=phone(1).id;
  for (bool enabled : {false,true}) {
    assert(registry.setEnabled(replacement.id,RequestId{uint8_t(20+enabled)},
                               registry.state()->revision,target,enabled).status==Status::Ok);
  }
  size_t length=0;
  assert(!authority.process(frame,sizeof(frame),reply,length,4));
  mbedtls_x509_crt_free(&cert);
  printf("Converted store loaded, four full pages, 18 maximum-size trust anchors, owner recovery passed.\n");
}

static void legacyWire() {
  Memory storage;
  Registry registry(storage);
  Setup setup;
  Counter output;
  Id gate{}, owner{1}, tenant{2};
  memcpy(gate.data(), gateId, 32);
  auto device = [](uint8_t id) {
    Device d{};
    d.id[0] = d.der[0] = id;
    d.derSize = 1;
    strcpy(d.label, "Test");
    return d;
  };
  registry.load(gate);
  assert(registry.provision(gate, device(1), Id{90}).status == Status::Ok);
  for (uint8_t i = 2; i <= 7; ++i)
    assert(registry.grant(owner, RequestId{i}, i - 1, device(i)).status == Status::Ok);
  uint8_t reply[responseLimit]{};
  auto send = [&](const Id& actor, const uint8_t* bytes, size_t size, Status status, uint8_t flags) {
    const size_t n = dispatch(registry, setup, output, gate, actor, 0, bytes, size, reply);
    assert(n == 35 && reply[24] == uint8_t(status) && reply[26] == flags);
    if (status != Status::Ok)
      assert(std::all_of(reply + 27, reply + 35, [](uint8_t b) { return b == 0; }));
    if (status == Status::Invalid) assert(reply[25] == 0 && reply[23] == 0);
    assert(output.count == 0);
  };
  send(owner, legacyOnRequest, sizeof(legacyOnRequest), Status::Denied, 0);
  output.configured = true;
  send(owner, statusRequest, sizeof(statusRequest), Status::Ok, 2);
  send(tenant, legacyOnRequest, sizeof(legacyOnRequest), Status::Denied, 0);
  send(Id{99}, legacyOnRequest, sizeof(legacyOnRequest), Status::Denied, 0);
  for (size_t index : {size_t(1), size_t(2), size_t(24), sizeof(legacyOnRequest) - 1}) {
    std::vector<uint8_t> malformed(legacyOnRequest, legacyOnRequest + sizeof(legacyOnRequest));
    malformed[index] ^= 2;
    send(owner, malformed.data(), malformed.size(), Status::Invalid, 0);
  }
  std::vector<uint8_t> bad(legacyOnRequest, legacyOnRequest + sizeof(legacyOnRequest));
  bad[23] = 0;
  send(owner, bad.data(), bad.size(), Status::Invalid, 0);
  bad[23] = 7;
  bad.push_back(0);
  ++bad[1];
  send(owner, bad.data(), bad.size(), Status::Invalid, 0);
  bad.resize(56);
  bad[1] = 54;
  send(owner, bad.data(), bad.size(), Status::Invalid, 0);
  assert(registry.state()->revision == 7 && !registry.legacyActive(true));
  send(owner, legacyOnRequest, sizeof(legacyOnRequest), Status::Ok, 3);
  assert(sizeof(legacyOnResponse) == 35 && !memcmp(reply, legacyOnResponse, 35));
  assert(registry.load(gate) == Status::Ok && registry.legacyActive(true));
  send(tenant, statusRequest, sizeof(statusRequest), Status::Ok, 1);
  send(tenant, legacyOffRequest, sizeof(legacyOffRequest), Status::Denied, 1);
  output.configured = false;
  send(owner, statusRequest, sizeof(statusRequest), Status::Ok, 0);
  send(tenant, statusRequest, sizeof(statusRequest), Status::Ok, 0);
  send(owner, legacyOnRequest, sizeof(legacyOnRequest), Status::Denied, 0);
  output.configured = true;
  // Shared vectors may repeat a fixture request ID. Use a fresh one for
  // the second mutation and verify its echoed ID before comparing bytes.
  std::vector<uint8_t> off(legacyOffRequest, legacyOffRequest + sizeof(legacyOffRequest));
  if (!memcmp(off.data() + 4, legacyOnRequest + 4, 16)) off[4] ^= 128;
  send(owner, off.data(), off.size(), Status::Ok, 2);
  assert(!memcmp(reply + 4, off.data() + 4, 16));
  memcpy(reply + 4, legacyOffRequest + 4, 16);
  assert(sizeof(legacyOffResponse) == 35 && !memcmp(reply, legacyOffResponse, 35));
  assert(registry.load(gate) == Status::Ok && !registry.legacyActive(true));
  send(owner, legacyOnRequest, sizeof(legacyOnRequest), Status::Ok, 2);
  assert(reply[23] == 8 && registry.state()->revision == 9 && !registry.legacyActive(true));
  assert(registry.setEnabled(owner, RequestId{10}, 9, tenant, false).status == Status::Ok);
  assert(registry.setLegacy(owner, RequestId{11}, 10, true, true).status == Status::Ok);
  send(tenant, statusRequest, sizeof(statusRequest), Status::Ok, 1);
  assert(reply[25] == uint8_t(Role::Disabled));
  send(tenant, off.data(), off.size(), Status::Denied, 1);
  assert(registry.retireLegacy(owner, RequestId{12}, 11).status == Status::Ok);
  send(owner, statusRequest, sizeof(statusRequest), Status::Ok, 0);
  send(owner, legacyOnRequest, sizeof(legacyOnRequest), Status::Denied, 0);
  assert(registry.state()->legacy == Legacy::Retired && !registry.legacyActive(true));
}

int main(int argc, char**) {
#if MBEDTLS_VERSION_MAJOR == 4
  assert(psa_crypto_init() == PSA_SUCCESS);
#endif
  if (argc == 2) { capacityTrial(); return 0; }
  legacyWire();
  Device decoded{};
  assert(decodeDevice(phoneDer, sizeof(phoneDer), decoded));
  assert(memcmp(decoded.id.data(), phoneId, 32) == 0);
  std::vector<uint8_t> altered(phoneDer, phoneDer + sizeof(phoneDer));
  altered.back() ^= 1;
  assert(!decodeDevice(altered.data(), altered.size(), decoded));
  altered.back() ^= 1;
  altered.push_back(0);
  assert(!decodeDevice(altered.data(), altered.size(), decoded));
  Memory memory;
  Registry registry(memory);
  Setup setup;
  Counter output;
  Id gate{}, tenant{}, owner{}, recovery{};
  memcpy(gate.data(), gateId, 32);
  memcpy(tenant.data(), phoneId, 32);
  owner[0] = 9;
  recovery[0] = 7;
  RequestId local{};
  local[0] = 1;
  Device selected{};
  selected.id = owner;
  selected.derSize = 1;
  selected.der[0] = 42;
  strcpy(selected.label, "Owner");
  registry.load(gate);
  assert(registry.canProvision());
  assert(setup.stage(registry, selected, recovery, nullptr, local, 10));
  assert(!setup.pending(120010));
  assert(setup.stage(registry, selected, recovery, nullptr, local, 10));
  uint8_t response[responseLimit];
  auto send = [&](const Id& actor, const uint8_t* data, size_t size) {
    size_t length = dispatch(registry, setup, output, gate, actor, 11, data, size, response);
    assert(length >= 35 && length == size_t(response[0] * 256 + response[1] + 2));
    assert(memcmp(response + 2, data + 2, 18) == 0);
    return static_cast<Status>(response[24]);
  };
  assert(send(tenant, statusRequest, sizeof(statusRequest)) == Status::Denied);
  assert(send(owner, pedRequest, sizeof(pedRequest)) == Status::Denied);
  assert(send(owner, statusRequest, sizeof(statusRequest)) == Status::Ok);
  assert(response[25] == 2);
  assert(!setup.pending(11));
  assert(setup.takeCommitted() && !setup.takeCommitted());
  uint8_t grant[sizeof(grantRequest)];
  memcpy(grant, grantRequest, sizeof(grant));
  grant[23] = 1;
  assert(send(owner, grant, sizeof(grant)-1) == Status::Invalid);
  grant[24] ^= 1;
  assert(send(owner, grant, sizeof(grant)) == Status::Invalid);
  grant[24] ^= 1;
  assert(send(owner, grant, sizeof(grant)) == Status::Ok);
  assert(memcmp(response + 35, tenant.data(), 32) == 0);
  assert(send(owner, listRequest, sizeof(listRequest)) == Status::Ok);
  assert(memcmp(response + 35, listResponse + 35, sizeof(listResponse)-35) == 0);
  assert(send(tenant, listRequest, sizeof(listRequest)) == Status::Denied);
  assert(send(tenant, grant, sizeof(grant)) == Status::Denied);
  assert(send(tenant, statusRequest, sizeof(statusRequest)) == Status::Ok && response[25] == 1);
  assert(memcmp(response + 27, pedRequest + 56, 8) == 0);
  // Old clients must fail closed, even for otherwise valid management frames.
  auto old = std::vector<uint8_t>(revokeRequest, revokeRequest + sizeof(revokeRequest));
  old[2] = 2;
  old[23] = 2;
  assert(dispatch(registry, setup, output, gate, owner, 11, old.data(), old.size(), response) == 35);
  assert(response[2] == 3 && response[24] == uint8_t(Status::Invalid) && response[25] == 0);
  assert(registry.role(tenant) == Role::Tenant);
  output.available = false;
  assert(send(tenant, pedRequest, sizeof(pedRequest)) == Status::Busy);
  output.available = true;
  assert(send(tenant, pedRequest, sizeof(pedRequest)) == Status::Ok);
  assert(send(tenant, pedRequest, sizeof(pedRequest)) == Status::Conflict);
  assert(std::all_of(response+27, response+35, [](uint8_t b){return b==0;}));
  uint8_t change[sizeof(disableRequest)];
  memcpy(change, disableRequest, sizeof(change));
  change[4] ^= 10;
  change[23] = 2;
  change[sizeof(change)-1] = 2;
  assert(send(owner, change, sizeof(change)) == Status::Invalid);
  change[sizeof(change)-1] = 0;
  assert(send(tenant, change, sizeof(change)) == Status::Denied);
  assert(send(owner, change, sizeof(change)) == Status::Ok);
  assert(send(owner, change, sizeof(change)) == Status::Ok);
  assert(registry.load(gate) == Status::Ok);
  assert(send(tenant, statusRequest, sizeof(statusRequest)) == Status::Ok);
  assert(response[25] == 3 && std::all_of(response+27, response+35, [](uint8_t b){return b==0;}));
  assert(send(tenant, listRequest, sizeof(listRequest)) == Status::Denied);
  assert(send(tenant, pedRequest, sizeof(pedRequest)) == Status::Denied);
  assert(send(owner, listRequest, sizeof(listRequest)) == Status::Ok);
  assert(response[70] == 0 && response[74] == 3);
  memcpy(change, enableRequest, sizeof(change));
  change[4] ^= 11;
  change[23] = 3;
  assert(send(owner, change, sizeof(change)) == Status::Ok);
  assert(send(tenant, pedRequest, sizeof(pedRequest)) == Status::Conflict);
  assert(output.count == 1);
  uint8_t revoke[sizeof(revokeRequest)];
  memcpy(revoke, revokeRequest, sizeof(revoke));
  revoke[4] ^= 1;
  revoke[23] = 4;
  assert(send(owner, revoke, sizeof(revoke)) == Status::Ok);
  assert(send(tenant, pedRequest, sizeof(pedRequest)) == Status::Denied);
  assert(registry.load(gate) == Status::Ok);
  assert(send(tenant, pedRequest, sizeof(pedRequest)) == Status::Denied);
  assert(send(tenant, statusRequest, sizeof(statusRequest)) == Status::Denied);
  // A historical receipt cannot grant access again.
  assert(send(owner, grant, sizeof(grant)) == Status::Ok);
  assert(registry.role(tenant) == Role::None);
  grant[4] ^= 2;
  grant[23] = 5;
  assert(send(owner, grant, sizeof(grant)) == Status::Ok);
  assert(send(tenant, pedRequest, sizeof(pedRequest)) == Status::Conflict);
  assert(send(owner, revoke, sizeof(revoke)) == Status::Ok);
  assert(registry.role(tenant) == Role::Tenant);
  assert(send(tenant, statusRequest, sizeof(statusRequest)) == Status::Ok);
  uint8_t fresh[sizeof(pedRequest)];
  memcpy(fresh, pedRequest, sizeof(fresh));
  memcpy(fresh + 56, response + 27, 8);
  fresh[4] ^= 3;
  assert(send(tenant, fresh, sizeof(fresh)) == Status::Ok);
  assert(send(tenant, fresh, sizeof(fresh)) == Status::Conflict);
  assert(output.count == 2);

  // Recovery still needs both local authorization and proof by the replacement.
  Id replacement{};
  replacement[0] = 12;
  selected.id = replacement;
  Id next{8}, wrong{99};
  assert(!setup.stage(registry, selected, next, &wrong, local, 10));
  assert(setup.stage(registry, selected, next, &recovery, local, 10));
  assert(send(owner, statusRequest, sizeof(statusRequest)) == Status::Ok);
  assert(!setup.takeCommitted());
  assert(send(replacement, statusRequest, sizeof(statusRequest)) == Status::Ok);
  assert(setup.takeCommitted());
  assert(registry.load(gate) == Status::Ok);
  assert(registry.role(replacement) == Role::Owner);
  assert(registry.isRevoked(owner) && !registry.isRevoked(tenant));
}
