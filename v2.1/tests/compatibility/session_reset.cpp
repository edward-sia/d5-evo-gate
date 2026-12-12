#include "tls/session.h"
#include "tls/tls_session.h"
#include "vectors.h"
#include <openssl/ssl.h>

#include <cassert>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace {
using Frame = std::vector<uint8_t>;

void deliverClientBytes(SSL* phone) {
  BIO* outbound = SSL_get_wbio(phone);
  uint8_t part[18];
  while (BIO_pending(outbound)) {
    const int n = BIO_read(outbound, part, sizeof(part));
    assert(n > 0 && transport::advanceTLS(part, n));
  }
}

void deliverControllerBytes(SSL* phone) {
  uint8_t part[18];
  while (transport::hasOutput()) {
    const int n = transport::takeOutput(part, sizeof(part));
    assert(n > 0 && BIO_write(SSL_get_rbio(phone), part, n) == n);
  }
}

Frame exchange(const std::string& identity, const Frame& request, bool loseReply = false) {
  std::unique_ptr<SSL_CTX, decltype(&SSL_CTX_free)> ctx(SSL_CTX_new(TLS_client_method()), SSL_CTX_free);
  assert(ctx);
  assert(SSL_CTX_set_max_proto_version(ctx.get(), TLS1_2_VERSION));
  assert(SSL_CTX_load_verify_locations(ctx.get(), ".gate-local/v2/root.pem", nullptr));
  SSL_CTX_set_verify(ctx.get(), SSL_VERIFY_PEER, nullptr);
  assert(SSL_CTX_use_certificate_file(ctx.get(), (identity + ".pem").c_str(), SSL_FILETYPE_PEM));
  assert(SSL_CTX_use_PrivateKey_file(ctx.get(), (identity + ".key").c_str(), SSL_FILETYPE_PEM));
  std::unique_ptr<SSL, decltype(&SSL_free)> phone(SSL_new(ctx.get()), SSL_free);
  assert(phone && SSL_set1_host(phone.get(), "gate.local"));
  SSL_set_bio(phone.get(), BIO_new(BIO_s_mem()), BIO_new(BIO_s_mem()));
  SSL_set_connect_state(phone.get());
  assert(transport::beginSession() == 0);
  while (true) {
    const int result = SSL_do_handshake(phone.get());
    if (result == 1) break;
    assert(SSL_get_error(phone.get(), result) == SSL_ERROR_WANT_READ);
    deliverClientBytes(phone.get());
    assert(transport::hasOutput());
    deliverControllerBytes(phone.get());
  }
  assert(SSL_write(phone.get(), request.data(), request.size()) == int(request.size()));
  deliverClientBytes(phone.get());
  assert(transport::replied() && transport::hasOutput());
  Frame reply;
  if (!loseReply) {
    deliverControllerBytes(phone.get());
    reply.resize(35);
    assert(SSL_read(phone.get(), reply.data(), reply.size()) == int(reply.size()));
    assert(!memcmp(reply.data() + 2, request.data() + 2, 18));
  }
  transport::resetSession();
  assert(!transport::hasOutput() && !transport::replied());
  return reply;
}
}

void verifySessionReset(const access_v2::Id& gate) {
  using namespace access_v2;
  Frame status(statusRequest, statusRequest + sizeof(statusRequest));
  memcpy(status.data() + 24, gate.data(), gate.size());
  const auto owner = exchange("owner", status);
  assert(owner[24] == uint8_t(Status::Ok) && owner[25] == uint8_t(Role::Owner));
  const auto tenant = exchange("tenant", status);
  assert(tenant[24] == uint8_t(Status::Ok) && tenant[25] == uint8_t(Role::Tenant));

  Frame ped(pedRequest, pedRequest + sizeof(pedRequest));
  memcpy(ped.data() + 24, gate.data(), gate.size());
  memcpy(ped.data() + 56, tenant.data() + 27, 8);
  exchange("tenant", ped, true);
  assert(exchange("owner", status) == owner);
  const auto replay = exchange("tenant", ped);
  assert(replay[24] == uint8_t(Status::Conflict));
}
