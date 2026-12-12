#include "tls/session.h"
#include "tls/tls_session.h"
#include "transport/diagnostics.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <unistd.h>

namespace transport {
void requireSuccess(int code) { if (code) std::exit(2); }
void measure(const char* name) { std::fprintf(stderr, "%s\n", name); }
void rejected(const char* name, int code) { std::fprintf(stderr, "%s (%d)\n", name, code); }
}

namespace access_v2 {
struct Files : Store {
  std::string path(Record r) { return "state/" + std::to_string(static_cast<int>(r)); }
  bool pristine() override { return std::filesystem::is_empty("state"); }
  Read read(Record r, uint8_t* bytes, size_t capacity, size_t& size) override {
    if (!std::filesystem::exists(path(r))) return Read::Missing;
    size = std::filesystem::file_size(path(r));
    if (size > capacity) return Read::Error;
    std::ifstream file(path(r), std::ios::binary);
    return file.read(reinterpret_cast<char*>(bytes), size) ? Read::Found : Read::Error;
  }
  bool write(Record r, const uint8_t* bytes, size_t size) override {
    std::ofstream file(path(r), std::ios::binary);
    file.write(reinterpret_cast<const char*>(bytes), size);
    file.close();
    return file.good();
  }
} files;
struct Simulated : Output {
  bool legacyConfigured() const override { return true; }
  bool ready() override { return true; }
  bool pulse() override {
    std::ofstream log("pulses", std::ios::app);
    log << "PED\n";
    log.close();
    return log.good();
  }
} output;
Registry registry(files);
Authority authority(registry, output);
bool prepareTrust(mbedtls_x509_crt& roots) { return authority.trust(roots, 0); }
bool selectPeer(const mbedtls_x509_crt* cert) {
  const bool matched = authority.select(cert);
  if (matched) std::fprintf(stderr, "Exact client certificate matched\n");
  return matched;
}
bool processRequest(const uint8_t* data, size_t size, uint8_t* reply, size_t& length) {
  return authority.process(data, size, reply, length, 1);
}
}

void verifySessionReset(const access_v2::Id& gate);

int main(int argc, char** argv) {
  using namespace access_v2;
  std::filesystem::create_directory("state");
  authority.load(transport::configureTLS());
  if (argc == 2 && !strcmp(argv[1], "--session-reset")) {
    verifySessionReset(authority.gate());
    return 0;
  }
  if (argc == 2) {
    std::ifstream file(argv[1], std::ios::binary);
    uint8_t bytes[kMaxDer + 1];
    file.read(reinterpret_cast<char*>(bytes), sizeof(bytes));
    auto hex = [](const uint8_t* data, size_t size) {
      std::string value;
      const char* digits = "0123456789abcdef";
      for (size_t i = 0; i < size; ++i) {
        value += digits[data[i] >> 4];
        value += digits[data[i] & 15];
      }
      return value;
    };
    auto line = "SETUP " + hex(authority.gate().data(), 32) + " " + std::string(64, '1') +
                " " + hex(bytes, file.gcount());
    if (!stageSelection(line.data(), registry, authority.setup, authority.gate(), RequestId{1}, 0)) return 2;
  }
  if (transport::beginSession()) return 2;
  uint8_t bytes[18];
  for (;;) {
    ssize_t count = read(STDIN_FILENO, bytes, sizeof(bytes));
    if (count <= 0) break;
    if (!transport::advanceTLS(bytes, count)) return 1;
    while (transport::hasOutput()) {
      auto size = transport::takeOutput(bytes, sizeof(bytes));
      if (write(STDOUT_FILENO, bytes, size) != ssize_t(size)) return 1;
    }
  }
  return transport::replied() ? 0 : 1;
}
