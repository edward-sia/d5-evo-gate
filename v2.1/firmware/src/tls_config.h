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
#error Unsupported TLS version
#endif
#include <mbedtls/ssl.h>
#include "access_hooks.h"
#include "gate_identity.h"
#include "mailbox.h"

namespace transport {
void requireSuccess(int result);
void measure(const char* event);
void rejected(const char* reason, int result);

mbedtls_x509_crt root, certificate;
mbedtls_pk_context key;
mbedtls_ssl_config config;
mbedtls_ssl_context session;
const int suites[] = {MBEDTLS_TLS_ECDHE_ECDSA_WITH_AES_128_GCM_SHA256, 0};

bool allowedClient(const mbedtls_x509_crt* peer) { return access_v2::selectPeer(peer); }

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
  mbedtls_ssl_conf_cert_req_ca_list(&config, MBEDTLS_SSL_CERT_REQ_CA_LIST_DISABLED);
  mbedtls_ssl_conf_ca_chain(&config, &root, nullptr);
  mbedtls_ssl_conf_authmode(&config, MBEDTLS_SSL_VERIFY_REQUIRED);
  requireSuccess(mbedtls_ssl_conf_own_cert(&config, &certificate, &key));
}

}
