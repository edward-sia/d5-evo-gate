#include "protocol.h"
#include <cstring>

namespace access_v2 {
namespace {
int nibble(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  return -1;
}

bool decode(const char* text, uint8_t* bytes, size_t size) {
  if (!text || strlen(text) != size * 2) return false;
  for (size_t i = 0; i < size; ++i) {
    int a = nibble(text[i * 2]), b = nibble(text[i * 2 + 1]);
    if (a < 0 || b < 0) return false;
    bytes[i] = (a << 4) | b;
  }
  return true;
}

bool verifier(const char* text, Id& result) {
  Id secret{};
  bool ok = decode(text, secret.data(), secret.size()) && secret != Id{} &&
            hashBytes(secret.data(), secret.size(), result);
  volatile uint8_t* wipe = secret.data();
  for (size_t i = 0; i < secret.size(); ++i) wipe[i] = 0;
  return ok;
}

}  // namespace

bool stageSelection(char* line, Registry& registry, Setup& setup, const Id& expectedGate,
                    const RequestId& request, uint32_t now) {
  char* rest = nullptr;
  const char* command = strtok_r(line, " ", &rest);
  if (!command) return false;
  const bool recover = strcmp(command, "RECOVER") == 0;
  if (!recover && strcmp(command, "SETUP") != 0) return false;
  Id gate{}, previous{}, next{};
  if (!decode(strtok_r(nullptr, " ", &rest), gate.data(), gate.size()) || gate != expectedGate) return false;
  if (recover && !verifier(strtok_r(nullptr, " ", &rest), previous)) return false;
  if (!verifier(strtok_r(nullptr, " ", &rest), next)) return false;
  const char* text = strtok_r(nullptr, " ", &rest);
  if (!text || strtok_r(nullptr, " ", &rest)) return false;
  size_t size = strlen(text) / 2;
  uint8_t der[kMaxDer];
  Device device{};
  if (!size || size > sizeof(der) || !decode(text, der, size) || !decodeDevice(der, size, device)) return false;
  strcpy(device.label, "Owner");
  return setup.stage(registry, device, next, recover ? &previous : nullptr, request, now);
}
}  // namespace access_v2
