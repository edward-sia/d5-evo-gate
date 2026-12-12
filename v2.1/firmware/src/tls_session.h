#pragma once
#include "tls_config.h"

namespace transport {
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

ByteQueue<access_v2::requestLimit> request;

enum class Stage { Handshake, Application, Replied };
Stage stage = Stage::Handshake;

bool exchangeRequest() {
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
  stage = Stage::Replied;
  measure("Acknowledged");
  return true;
}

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
  return exchangeRequest();
}

int beginSession() {
  if (!access_v2::prepareTrust(root)) return -1;
  int result = mbedtls_ssl_setup(&session, &config);
  if (result == 0) mbedtls_ssl_set_bio(&session, nullptr, sendBytes, receiveBytes, nullptr);
  return result;
}

void resetSession() {
  mbedtls_ssl_free(&session);
  mbedtls_ssl_init(&session);
  request.used = 0;
  mbedtls_x509_crt_free(&root);
  mbedtls_x509_crt_init(&root);
  incoming.used = outgoing.used = 0;
  stage = Stage::Handshake;
}
}
