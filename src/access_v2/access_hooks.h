#pragma once
#include <mbedtls/x509_crt.h>
#include "protocol.h"

namespace access_v2 {
bool publicId(const mbedtls_x509_crt& cert, Id& id);
bool prepareTrust(mbedtls_x509_crt& anchors);
bool selectPeer(const mbedtls_x509_crt* peer);
bool processRequest(const uint8_t* data, size_t size, uint8_t* response, size_t& responseSize);
void initializeOutput();
void initialize(const mbedtls_x509_crt& gate);
void service(bool idle);
#ifdef D5_LEGACY_COMPAT
class LegacySession;
LegacySession& legacySession();
bool legacyAllowed();
bool legacyReady();
#endif
}  // namespace access_v2
