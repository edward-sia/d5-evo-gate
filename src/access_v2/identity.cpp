#include "protocol.h"

#include <cstring>
#include <mbedtls/asn1.h>
#include <mbedtls/version.h>
#include <mbedtls/x509_crt.h>
#if MBEDTLS_VERSION_MAJOR == 4
#include <psa/crypto.h>
#else
#include <mbedtls/sha256.h>
#endif

namespace access_v2 {
bool hashBytes(const uint8_t* data, size_t size, Id& result) {
#if MBEDTLS_VERSION_MAJOR == 4
  size_t written = 0;
  return psa_hash_compute(PSA_ALG_SHA_256, data, size, result.data(), result.size(), &written) == PSA_SUCCESS &&
         written == result.size();
#else
  return mbedtls_sha256_ret(data, size, result.data(), 0) == 0;
#endif
}

bool publicId(const mbedtls_x509_crt& cert, Id& id) {
  // Canonical DER SubjectPublicKeyInfo for an uncompressed P-256 point.
  static const uint8_t prefix[] = {
    0x30,0x59,0x30,0x13,0x06,0x07,0x2a,0x86,0x48,0xce,0x3d,0x02,0x01,
    0x06,0x08,0x2a,0x86,0x48,0xce,0x3d,0x03,0x01,0x07,0x03,0x42,0x00,0x04
  };
  return cert.pk_raw.len == sizeof(prefix) + 64 &&
         memcmp(cert.pk_raw.p, prefix, sizeof(prefix)) == 0 &&
         hashBytes(cert.pk_raw.p, cert.pk_raw.len, id);
}

static bool selfSigned(mbedtls_x509_crt& cert) {
  if (cert.issuer_raw.len != cert.subject_raw.len ||
      memcmp(cert.issuer_raw.p, cert.subject_raw.p, cert.issuer_raw.len) != 0) return false;
  // A directly trusted leaf may skip signature validation in the chain builder.
  // Check its ECDSA/SHA-256 signature before reserving a registry entry.
  static const uint8_t algorithm[] = {0x30,0x0a,0x06,0x08,0x2a,0x86,0x48,0xce,0x3d,0x04,0x03,0x02};
  auto* signature = cert.tbs.p + cert.tbs.len;
  const auto* end = cert.raw.p + cert.raw.len;
  if (size_t(end - signature) < sizeof(algorithm) || memcmp(signature, algorithm, sizeof(algorithm))) return false;
  signature += sizeof(algorithm);
  size_t length = 0;
  if (mbedtls_asn1_get_bitstring_null(&signature, end, &length) != 0 || length != size_t(end - signature))
    return false;
  Id digest{};
  return hashBytes(cert.tbs.p, cert.tbs.len, digest) &&
         mbedtls_pk_verify(&cert.pk, MBEDTLS_MD_SHA256, digest.data(), digest.size(), signature, length) == 0;
}

bool decodeDevice(const uint8_t* der, size_t size, Device& device) {
  if (!der || !size || size > kMaxDer) return false;
  mbedtls_x509_crt cert;
  mbedtls_x509_crt_init(&cert);
  const bool valid = mbedtls_x509_crt_parse_der(&cert, der, size) == 0 &&
                     cert.raw.len == size && publicId(cert, device.id) && selfSigned(cert);
  mbedtls_x509_crt_free(&cert);
  if (!valid) return false;
  memcpy(device.der, der, size);
  device.derSize = size;
  return true;
}
}  // namespace access_v2
