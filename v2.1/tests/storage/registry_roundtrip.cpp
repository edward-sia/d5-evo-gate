#include <access_registry.h>
#include <cassert>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

using namespace access_v2;

class Records final : public Store {
 public:
  explicit Records(const std::string& directory) : directory_(directory) {}

  bool pristine() override {
    for (int i = 0; i < 6; ++i) {
      if (std::ifstream(path(static_cast<Record>(i)))) return false;
    }
    return true;
  }

  Read read(Record key, uint8_t* data, size_t limit, size_t& size) override {
    std::ifstream file(path(key), std::ios::binary);
    if (!file) return Read::Missing;
    const std::vector<char> bytes(std::istreambuf_iterator<char>(file), {});
    if (bytes.size() > limit) return Read::Error;
    size = bytes.size();
    memcpy(data, bytes.data(), size);
    return Read::Found;
  }

  bool write(Record key, const uint8_t* data, size_t size) override {
    std::ofstream file(path(key), std::ios::binary);
    file.write(reinterpret_cast<const char*>(data), size);
    file.close();
    std::ofstream trace(directory_ + "/writes", std::ios::binary | std::ios::app);
    trace << static_cast<int>(key) << " " << size << "\n";
    trace.write(reinterpret_cast<const char*>(data), size);
    trace.close();
    return file.good() && trace.good();
  }

 private:
  std::string path(Record key) const { return directory_ + "/" + std::to_string(static_cast<int>(key)); }
  const std::string directory_;
};

Device phone(uint8_t id) {
  Device result{};
  result.id[0] = result.der[0] = id;
  result.derSize = 1;
  strcpy(result.label, "Same label");
  strcpy(result.unit, "2B");
  return result;
}

Device maximumPhone(uint8_t id) {
  Device device = phone(id);
  device.derSize = kMaxDer;
  memset(device.der, id, kMaxDer);
  memset(device.label, 'x', kMaxLabel);
  memset(device.unit, 'y', kMaxUnit);
  return device;
}

void fullRoster(Registry& registry, bool write) {
  const Id gate{90}, owner{1};
  if (write) {
    assert(registry.load(gate) == Status::Storage && registry.canProvision());
    assert(registry.provision(gate, maximumPhone(1), Id{80}).status == Status::Ok);
    for (uint8_t i = 1; i <= kMaxTenants; ++i) {
      const auto tenant = maximumPhone(i + 1);
      assert(registry.grant(owner, RequestId{i}, i, tenant).status == Status::Ok);
      const auto token = registry.pedToken(tenant.id);
      assert(registry.acceptPed(tenant.id, RequestId{1}, token).status == Status::Ok);
    }
    assert(registry.acceptPed(owner, RequestId{1}, registry.pedToken(owner)).status == Status::Ok);
    for (uint8_t i = 0; i < kMaxRevoked; ++i) {
      const auto previous = static_cast<uint8_t>(80 + i);
      const auto next = static_cast<uint8_t>(previous + 1);
      assert(registry.recover(Id{previous}, RequestId{next}, registry.state()->revision,
                              maximumPhone(18 + i), Id{next}).status == Status::Ok);
    }
  }
  assert(registry.load(gate) == Status::Ok);
  assert(registry.state()->tenantCount == 16 && registry.state()->receiptCount == 8);
  assert(registry.state()->revokedCount == 32 && registry.isRevoked(owner));
  assert(registry.role(Id{49}) == Role::Owner);
  assert(registry.pedToken(Id{17}) == ((uint64_t(17) << 32) | 2));
}

int main(int argc, char** argv) {
  assert(argc == 4);
  Records store(argv[1]);
  Registry registry(store);
  if (std::string(argv[3]) == "full") {
    fullRoster(registry, std::string(argv[2]) == "write");
    return 0;
  }
  const Id gate{90}, owner{1}, tenant{2};
  const auto token = (uint64_t(2) << 32) | 1;
  if (std::string(argv[2]) == "write") {
    assert(registry.load(gate) == Status::Storage && registry.canProvision());
    assert(registry.provision(gate, phone(1), Id{31}).status == Status::Ok);
    assert(registry.grant(owner, RequestId{1}, 1, phone(2)).status == Status::Ok);
    assert(registry.acceptPed(tenant, RequestId{2}, token).status == Status::Ok);
    assert(registry.setEnabled(owner, RequestId{3}, 2, tenant, false).status == Status::Ok);
    assert(registry.recover(Id{31}, RequestId{4}, 3, phone(3), Id{32}).status == Status::Ok);
  }
  assert(registry.load(gate) == Status::Ok);
  assert(registry.state()->revision == 4);
  assert(registry.role(tenant) == Role::Disabled && registry.pedToken(tenant) == 0);
  assert(registry.isRevoked(owner) && registry.role(Id{3}) == Role::Owner);
  assert(registry.acceptPed(tenant, RequestId{2}, token).status == Status::Denied);
}
