#include "session.h"
#include <cstring>

namespace access_v2 {
void Authority::load(const mbedtls_x509_crt& cert) {
  loaded_ = publicId(cert, gate_);
  if (loaded_) registry_.load(gate_);
}

bool Authority::trust(mbedtls_x509_crt& anchors, uint32_t now) {
  actor_.fill(0);
  trusted_ = nullptr;
  if (!loaded_) return false;
  auto add = [&](const Device& d) {
    return mbedtls_x509_crt_parse_der(&anchors, d.der, d.derSize) == 0;
  };
  const State* state = registry_.state();
  if (state) {
    if (!add(state->owner)) return false;
    for (size_t i = 0; i < state->tenantCount; ++i)
      if (!add(state->tenants[i])) return false;
  }
  const Device* pending = setup.pending(now);
  if (pending && !add(*pending)) return false;
  if (!state && !pending) return false;
  trusted_ = &anchors;
  return true;
}

bool Authority::select(const mbedtls_x509_crt* peer) {
  actor_.fill(0);
  // Each trust anchor is an exact, locally approved self-issued leaf. Match
  // again by full DER so a different certificate with the same issuer fails.
  if (!peer) return false;
  for (const auto* leaf = trusted_; leaf; leaf = leaf->next) {
    if (leaf->raw.len == peer->raw.len && memcmp(leaf->raw.p, peer->raw.p, peer->raw.len) == 0) {
      if (!publicId(*peer, actor_)) return false;
      const Device* current = registry_.device(actor_);
      generation_ = current ? current->generation : 0;  // Zero only for staged setup.
      return true;
    }
  }
  return false;
}

bool Authority::process(const uint8_t* data, size_t size, uint8_t* reply, size_t& length, uint32_t now) {
  if (!loaded_ || actor_ == Id{}) return false;
  const Device* current = registry_.device(actor_);
  if ((current ? current->generation : 0) != generation_) return false;
  length = dispatch(registry_, setup, output_, gate_, actor_, now, data, size, reply);
  return length != 0;
}
}  // namespace access_v2
