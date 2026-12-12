#pragma once
#include <mbedtls/x509_crt.h>

namespace transport {
const mbedtls_x509_crt& configureTLS();
int beginSession();
bool advanceTLS(const uint8_t* bytes, size_t size);
bool replied();
bool hasOutput();
size_t takeOutput(uint8_t* bytes, size_t limit);
void resetSession();
}
