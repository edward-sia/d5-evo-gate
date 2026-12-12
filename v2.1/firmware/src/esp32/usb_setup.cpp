#include "usb_setup.h"
#include <Arduino.h>
#include <esp_random.h>

namespace access_v2 {
namespace usb {
namespace {
constexpr size_t maxLine = 64 + 64 + 64 + 2 * kMaxDer + 32;
char line[maxLine];
size_t used = 0;
bool discard = false;
uint32_t lastByte = 0;

bool localCommand(Registry& registry, Authority& authority) {
  if (strcmp(line, "INFO") == 0) {
    Serial.print("GATE ");
    for (uint8_t b : authority.gate()) Serial.printf("%02x", b);
    Serial.printf(" %s\n", registry.state() ? "configured" : registry.canProvision() ? "blank" : "locked");
    return true;
  }
  if (strcmp(line, "CANCEL") == 0) {
    authority.setup.cancel();
    return true;
  }
  RequestId request{};
  esp_fill_random(request.data(), request.size());
  return stageSelection(line, registry, authority.setup, authority.gate(), request, millis());
}
}

void service(bool idle, Registry& registry, Authority& authority) {
  if (used && (!idle || uint32_t(millis() - lastByte) > 3000)) {
    explicit_bzero(line, sizeof(line));
    used = 0;
    discard = true;
  }
  for (int budget = 256; budget && Serial.available(); --budget) {
    int c = Serial.read();
    lastByte = millis();
    if (!idle) discard = true;
    if (c == '\n') {
      line[used] = 0;
      bool accepted = !discard && localCommand(registry, authority);
      explicit_bzero(line, sizeof(line));
      used = 0;
      discard = false;
      Serial.println(accepted ? "LOCAL OK" : "LOCAL REFUSED");
    } else if (c != '\r') {
      if (c < 32 || c > 126 || used + 1 >= sizeof(line)) {
        explicit_bzero(line, sizeof(line));
        used = 0;
        discard = true;
      } else if (!discard) {
        line[used++] = char(c);
      }
    }
  }
}
}
}
