#pragma once
#include <mbedtls/x509_crt.h>
#include "protocol/protocol.h"

namespace access_v2 {
bool publicId(const mbedtls_x509_crt& cert, Id& id);
bool prepareTrust(mbedtls_x509_crt& anchors);
bool selectPeer(const mbedtls_x509_crt* peer);
bool processRequest(const uint8_t* data, size_t size, uint8_t* response, size_t& responseSize);
}
