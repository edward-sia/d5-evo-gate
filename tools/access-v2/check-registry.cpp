// Read the six extracted records through the same decoder used on the gate.
#include "access_registry.h"
#include <fstream>
#include <iostream>
#include <string>

using namespace access_v2;
struct Files : Store {
  bool pristine() override { return false; }
  bool write(Record, const uint8_t*, size_t) override { return false; }
  Read read(Record key, uint8_t* bytes, size_t capacity, size_t& size) override {
    const char* names[] = {"primary", "mirror", "seal", "ped_primary", "ped_mirror", "ped_seal"};
    std::ifstream file(std::string(names[static_cast<unsigned>(key)]) + ".bin",
                       std::ios::binary | std::ios::ate);
    if (!file || file.tellg() < 0 || size_t(file.tellg()) > capacity) return Read::Error;
    size = size_t(file.tellg());
    file.seekg(0);
    return file.read(reinterpret_cast<char*>(bytes), size) ? Read::Found : Read::Error;
  }
};

int main() {
  Files files;
  Registry registry(files);
  Id gate{};
  if (!std::cin.read(reinterpret_cast<char*>(gate.data()), gate.size()) ||
      registry.load(gate) != Status::Ok || registry.state()->legacy == Legacy::Grace) return 1;
  const State& s = *registry.state();
  std::cout << "Registry valid, revision " << s.revision << ", tenants "
            << unsigned(s.tenantCount) << ", shared access off or retired\n";
}
