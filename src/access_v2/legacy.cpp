#ifdef D5_LEGACY_COMPAT
#include "legacy.h"
#include <cstring>

namespace access_v2 {
namespace {
constexpr char digits[] = "0123456789ABCDEF";
constexpr char label[] = "D5-EVO-AUTH-V1|";
constexpr unsigned rounds = 2048;
constexpr uint32_t sessionMs = 30000, lockoutMs = 15000;
uint8_t upper(uint8_t c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }
void wipe(void* data, size_t size) {
  volatile uint8_t* p = static_cast<uint8_t*>(data);
  while (size--) *p++ = 0;
}
}

bool LegacySession::configured(const char* phrase) {
  if (!phrase) return false;
  const size_t n = strlen(phrase);
  return n && n <= maxPhrase && uint8_t(phrase[0]) > 32 && uint8_t(phrase[n-1]) > 32;
}

void LegacySession::rotate() {
  uint8_t bytes[16];
  random_(bytes, sizeof(bytes));
  for (size_t i = 0; i < sizeof(bytes); ++i) {
    challenge_[2*i] = digits[bytes[i] >> 4];
    challenge_[2*i+1] = digits[bytes[i] & 15];
  }
  challenge_[32] = 0;
}

void LegacySession::open(uint32_t now) {
  close();
  open_ = configured(phrase_);
  if (open_) rotate();
  auth(now);
}

void LegacySession::close() {
  // Keep the failure timer across disconnects. Never carry authorization.
  open_ = authorized_ = false;
  wipe(challenge_, sizeof(challenge_));
  cancelPrepared();
}

const char* LegacySession::auth(uint32_t now) {
  if (locked_ && uint32_t(now - deniedAt_) >= lockoutMs) locked_ = false;
  if (authorized_ && uint32_t(now - authorizedAt_) >= sessionMs) authorized_ = false;
  if (!open_ || locked_) return "denied";
  return authorized_ ? "authorized" : "required";
}

bool LegacySession::verify(const uint8_t* hex) {
  uint8_t input[32 + maxPhrase + 32]{};
  Id digest{};
  const size_t n = strlen(phrase_);
  memcpy(input, label, sizeof(label)-1);
  bool ok = true;
  for (unsigned i = 0; i < rounds; ++i) {
    const size_t prefix = i ? digest.size() : sizeof(label)-1;
    if (i) memcpy(input, digest.data(), digest.size());
    memcpy(input + prefix, phrase_, n);
    memcpy(input + prefix + n, challenge_, 32);
    if (!hashBytes(input, prefix+n+32, digest)) { ok = false; break; }
  }
  unsigned difference = 0;
  for (size_t i = 0; i < digest.size(); ++i) {
    difference |= upper(hex[2*i]) ^ digits[digest[i] >> 4];
    difference |= upper(hex[2*i+1]) ^ digits[digest[i] & 15];
  }
  wipe(input, sizeof(input));
  wipe(digest.data(), digest.size());
  return ok && difference == 0;
}

bool LegacySession::command(const uint8_t* data, size_t size, uint32_t now, bool allowed) {
  if (!allowed) { close(); return false; }
  auth(now);
  if (!open_ || locked_ || !data || !size || size > maxCommand || preparing()) return false;
  if (size >= 9 && !memcmp(data, "AUTHRESP ", 9)) {
    authorized_ = size == maxCommand && verify(data+9);
    rotate();
    if (authorized_) authorizedAt_ = now;
    else { locked_ = true; deniedAt_ = now; }
    return authorized_;
  }
  const bool pedestrian = (size == 3 && !memcmp(data, "PED", 3)) ||
                          (size == 7 && !memcmp(data, "TRIGGER", 7));
  return pedestrian && authorized_ && output_.ready() && output_.pulse();
}

bool LegacySession::prepare(size_t offset, const uint8_t* data, size_t size) {
  if (!open_ || !data || !size || offset != used_ || size > sizeof(prepared_)-used_) {
    cancelPrepared();
    return false;
  }
  memcpy(prepared_+used_, data, size);
  used_ += size;
  return true;
}

void LegacySession::cancelPrepared() {
  wipe(prepared_, sizeof(prepared_));
  used_ = 0;
}

bool LegacySession::execute(uint32_t now, bool allowed) {
  const size_t size = used_;
  used_ = 0;
  // Only the long authentication response may use prepare/execute.
  const bool ok = size == maxCommand && command(prepared_, size, now, allowed);
  cancelPrepared();
  return ok;
}
}
#endif

