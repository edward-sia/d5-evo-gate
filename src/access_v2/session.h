#pragma once
#include "access_hooks.h"

namespace access_v2 {
// Registry access is serialized on the controller loop, including local setup.
// Rebuild trust for each connection so revocation also removes the TLS anchor.
class Authority {
 public:
  Authority(Registry& registry, Output& output) : registry_(registry), output_(output) {}
  void load(const mbedtls_x509_crt& gateCert);
  bool trust(mbedtls_x509_crt& anchors, uint32_t now);
  bool select(const mbedtls_x509_crt* peer);
  bool process(const uint8_t* data, size_t size, uint8_t* reply, size_t& length, uint32_t now);
  const Id& gate() const { return gate_; }
  Setup setup;
 private:
  Registry& registry_;
  Output& output_;
  Id gate_{}, actor_{};
  Revision generation_ = 0;
  const mbedtls_x509_crt* trusted_ = nullptr;
  bool loaded_ = false;
};
}  // namespace access_v2
