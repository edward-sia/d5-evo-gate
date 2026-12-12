#pragma once
#include "access_hooks.h"

namespace access_v2 {
void initializeOutput();
void initialize(const mbedtls_x509_crt& gate);
void service(bool idle);
#ifdef D5_LEGACY_COMPAT
class LegacySession;
LegacySession& legacySession();
bool legacyAllowed();
bool legacyReady();
#endif
}
