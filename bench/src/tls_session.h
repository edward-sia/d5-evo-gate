#pragma once
#include <algorithm>
#include <mbedtls/version.h>
#if MBEDTLS_VERSION_MAJOR == 4
#include <psa/crypto.h>
#include <mbedtls/x509_crt.h>
#elif MBEDTLS_VERSION_MAJOR == 2
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#else
#error Unsupported bench TLS version
#endif
#include <mbedtls/ssl.h>
#ifdef D5_ACCESS_V2
#include "access_hooks.h"
#include "gate_identity.h"
#else
#include "../.local/identities.h"
#endif
#include "mailbox.h"

namespace bench {
void requireSuccess(int result);
void measure(const char* event);
void rejected(const char* reason, int result);

mbedtls_x509_crt root, certificate;
mbedtls_pk_context key;
mbedtls_ssl_config config;
mbedtls_ssl_context session;
const int suites[] = {MBEDTLS_TLS_ECDHE_ECDSA_WITH_AES_128_GCM_SHA256, 0};

#ifndef D5_ACCESS_V2
// Only the separate phone target consumes the operator-selected public leaves.
// Mbed TLS verifies possession during the handshake. Check exact membership too.
#ifdef D5_PHONE_BENCH
struct PhoneLeaf {
  const unsigned char* bytes;
  size_t size;
};
#include "../.local/phones.h"
static_assert(sizeof(phones) / sizeof(phones[0]) <= 2, "Two bench phones maximum");
#endif

bool allowedClient(const mbedtls_x509_crt* peer) {
  if (!peer) return false;
  if (peer->raw.len == sizeof(clientCert) &&
      memcmp(peer->raw.p, clientCert, sizeof(clientCert)) == 0) return true;
#ifdef D5_PHONE_BENCH
  for (const auto& phone : phones) {
    if (peer->raw.len == phone.size && memcmp(peer->raw.p, phone.bytes, phone.size) == 0)
      return true;
  }
#endif
  return false;
}

#else
bool allowedClient(const mbedtls_x509_crt* peer) { return access_v2::selectPeer(peer); }
#endif

// Check the leaf during chain validation. IDF 6 can release it before
// handshake completion. Preserve every validation flag set by Mbed TLS.
int verifyClient(void*, mbedtls_x509_crt* cert, int depth, uint32_t* flags) {
  if (depth == 0 && !allowedClient(cert)) {
    *flags |= MBEDTLS_X509_BADCERT_OTHER;
    rejected("Wrong bench client", 0);
  }
  return 0;
}

void configureTLS() {
#if MBEDTLS_VERSION_MAJOR == 4
  requireSuccess(psa_crypto_init());
#else
  static mbedtls_entropy_context entropy;
  static mbedtls_ctr_drbg_context randomSource;
  mbedtls_entropy_init(&entropy);
  mbedtls_ctr_drbg_init(&randomSource);
  requireSuccess(mbedtls_ctr_drbg_seed(&randomSource, mbedtls_entropy_func, &entropy, nullptr, 0));
#endif
  mbedtls_x509_crt_init(&root);
  mbedtls_x509_crt_init(&certificate);
  mbedtls_pk_init(&key);
  mbedtls_ssl_config_init(&config);
  mbedtls_ssl_init(&session);
#ifndef D5_ACCESS_V2
  requireSuccess(mbedtls_x509_crt_parse_der(&root, rootCert, sizeof(rootCert)));
#ifdef D5_PHONE_BENCH
  for (const auto& phone : phones)
    requireSuccess(mbedtls_x509_crt_parse_der(&root, phone.bytes, phone.size));
#endif
#endif
  requireSuccess(mbedtls_x509_crt_parse_der(&certificate, gateCert, sizeof(gateCert)));
  requireSuccess(mbedtls_pk_parse_key(&key, gateKey, sizeof(gateKey), nullptr, 0));
  requireSuccess(mbedtls_pk_check_pair(&certificate.pk, &key));
  requireSuccess(mbedtls_ssl_config_defaults(&config, MBEDTLS_SSL_IS_SERVER,
                                            MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT));
#if MBEDTLS_VERSION_MAJOR == 4
  static const uint16_t groups[] = {MBEDTLS_SSL_IANA_TLS_GROUP_SECP256R1, 0};
  mbedtls_ssl_conf_min_tls_version(&config, MBEDTLS_SSL_VERSION_TLS1_2);
  mbedtls_ssl_conf_max_tls_version(&config, MBEDTLS_SSL_VERSION_TLS1_2);
  mbedtls_ssl_conf_groups(&config, groups);
#else
  static const mbedtls_ecp_group_id curves[] = {MBEDTLS_ECP_DP_SECP256R1, MBEDTLS_ECP_DP_NONE};
  mbedtls_ssl_conf_min_version(&config, MBEDTLS_SSL_MAJOR_VERSION_3, MBEDTLS_SSL_MINOR_VERSION_3);
  mbedtls_ssl_conf_max_version(&config, MBEDTLS_SSL_MAJOR_VERSION_3, MBEDTLS_SSL_MINOR_VERSION_3);
  mbedtls_ssl_conf_curves(&config, curves);
  mbedtls_ssl_conf_rng(&config, mbedtls_ctr_drbg_random, &randomSource);
#endif
  mbedtls_ssl_conf_ciphersuites(&config, suites);
  mbedtls_ssl_conf_verify(&config, verifyClient, nullptr);
#ifdef D5_ACCESS_V2
  // The trust list contains individual phone leaves. Keep names out of the
  // pre-authentication CertificateRequest and keep its size independent of roster size.
  mbedtls_ssl_conf_cert_req_ca_list(&config, MBEDTLS_SSL_CERT_REQ_CA_LIST_DISABLED);
#endif
  mbedtls_ssl_conf_ca_chain(&config, &root, nullptr);
  mbedtls_ssl_conf_authmode(&config, MBEDTLS_SSL_VERIFY_REQUIRED);
  requireSuccess(mbedtls_ssl_conf_own_cert(&config, &certificate, &key));
}

ByteQueue<1024> incoming;
ByteQueue<4096> outgoing;
int receiveBytes(void*, uint8_t* data, size_t size) {
  if (!incoming.used) return MBEDTLS_ERR_SSL_WANT_READ;
  return incoming.take(data, size);
}
int sendBytes(void*, const uint8_t* data, size_t size) {
  if (!outgoing.append(data, size)) return MBEDTLS_ERR_SSL_BUFFER_TOO_SMALL;
  return static_cast<int>(size);
}

#ifdef D5_ACCESS_V2
ByteQueue<access_v2::requestLimit> request;
#endif

enum class Stage { Handshake, Application, Replied };
Stage stage = Stage::Handshake;
bool advanceTLS(const uint8_t* bytes, size_t size) {
  if (!incoming.append(bytes, size)) return false;
  if (stage == Stage::Handshake) {
    int result = mbedtls_ssl_handshake(&session);
    if (result == MBEDTLS_ERR_SSL_WANT_READ) return true;
    if (result != 0 || mbedtls_ssl_get_verify_result(&session) != 0) {
      rejected("Handshake rejected", result);
      return false;
    }
    stage = Stage::Application;
    measure("Authenticated");
  }
  if (stage == Stage::Replied) return false;
#ifdef D5_ACCESS_V2
  // A TLS read can split a length prefix or return multiple fields at once.
  for (;;) {
    int count = mbedtls_ssl_read(&session, request.data + request.used, sizeof(request.data) - request.used);
    if (count == MBEDTLS_ERR_SSL_WANT_READ) return true;
    if (count <= 0) return false;
    request.used += count;
    if (request.used < 2) continue;
    const size_t total = 2 + (size_t(request.data[0]) << 8) + request.data[1];
    if (total > sizeof(request.data) || request.used > total) return false;
    if (request.used != total) continue;
    if (mbedtls_ssl_get_bytes_avail(&session)) return false;
    uint8_t response[access_v2::responseLimit];
    size_t length = 0;
    if (!access_v2::processRequest(request.data, total, response, length) || !length) return false;
    if (mbedtls_ssl_write(&session, response, length) != int(length)) return false;
    break;
  }
#else
  uint8_t probe[2];
  int count = mbedtls_ssl_read(&session, probe, sizeof(probe));
  if (count == MBEDTLS_ERR_SSL_WANT_READ) return true;
  if (count != 1 || probe[0] != 'P') return false;
  const uint8_t ack = 'A';
  if (mbedtls_ssl_write(&session, &ack, 1) != 1) return false;
#endif
  stage = Stage::Replied;
  measure("Acknowledged");
  return true;
}

int beginSession() {
#ifdef D5_ACCESS_V2
  if (!access_v2::prepareTrust(root)) return -1;
#endif
  int result = mbedtls_ssl_setup(&session, &config);
  if (result == 0) mbedtls_ssl_set_bio(&session, nullptr, sendBytes, receiveBytes, nullptr);
  return result;
}

void resetSession() {
  mbedtls_ssl_free(&session);
  mbedtls_ssl_init(&session);
#ifdef D5_ACCESS_V2
  request.used = 0;
  mbedtls_x509_crt_free(&root);
  mbedtls_x509_crt_init(&root);
#endif
  incoming.used = outgoing.used = 0;
  stage = Stage::Handshake;
}
}  // namespace bench
