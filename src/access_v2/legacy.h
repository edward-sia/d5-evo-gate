#pragma once
#ifdef D5_LEGACY_COMPAT
#include "protocol.h"

namespace access_v2 {
// Temporary v1 pedestrian service. The controller loop owns this object.
// No BLE callback reads registry state or directly requests an output.
class LegacySession {
 public:
  using Random = void (*)(uint8_t*, size_t);
  static constexpr size_t maxCommand = 73;  // AUTHRESP + space + 64 hex digits
  static constexpr size_t maxPhrase = 128;
  static bool configured(const char* phrase);
  LegacySession(const char* phrase, Random random, Output& output)
      : phrase_(phrase), random_(random), output_(output) {}
  void open(uint32_t now);
  void close();
  const char* auth(uint32_t now);
  const char* challenge() const { return challenge_; }
  bool command(const uint8_t* data, size_t size, uint32_t now, bool allowed);
  bool prepare(size_t offset, const uint8_t* data, size_t size);
  void cancelPrepared();
  bool execute(uint32_t now, bool allowed);
  bool preparing() const { return used_ != 0; }

 private:
  const char* phrase_;
  Random random_;
  Output& output_;
  bool open_ = false, authorized_ = false, locked_ = false;
  uint32_t authorizedAt_ = 0, deniedAt_ = 0;
  char challenge_[33]{};
  uint8_t prepared_[maxCommand]{};
  size_t used_ = 0;
  void rotate();
  bool verify(const uint8_t* hex);
};
}
#endif

