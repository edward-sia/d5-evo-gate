#include <Arduino.h>
#include <esp_heap_caps.h>
#include "app_config.h"
#include "esp32/controller.h"
#include "gatt.h"
#include "legacy_gatt.h"
#include "runtime.h"
#include "tls/tls_session.h"
#include "transport/diagnostics.h"

namespace transport {
namespace {
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
PeerLink peerLink;
uint32_t started = 0;
bool initialized = false;
}

LockedPeer::LockedPeer() { portENTER_CRITICAL(&lock); }
LockedPeer::~LockedPeer() { portEXIT_CRITICAL(&lock); }
PeerLink* LockedPeer::operator->() const { return &peerLink; }

bool connected() { return LockedPeer()->connected(); }

void requireSuccess(int result) {
  if (result == 0) return;
  Serial.printf("Bench initialization stopped (%d)\n", result);
  for (;;) delay(1000);
}

void measure(const char* event) {
  Serial.printf("%s elapsed_ms=%lu free=%u min_free=%u largest=%u stack_min=%u\n", event,
                static_cast<unsigned long>(millis() - started), ESP.getFreeHeap(),
                ESP.getMinFreeHeap(), heap_caps_get_largest_free_block(MALLOC_CAP_8BIT),
                static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)));
}

void rejected(const char* reason, int result) {
  Serial.printf("%s (%d)\n", reason, result);
}

namespace {
bool sendNext(size_t limit) {
  if (limit < 20 || limit > maxFrameBytes) return false;
  uint8_t frame[maxFrameBytes];
  const uint16_t sequence = LockedPeer()->sendSequence;
  if (!sequence) return false;
  frame[0] = sequence >> 8;
  frame[1] = sequence & 0xff;
  const size_t size = 2 + takeOutput(frame + 2, limit - 2);
  uint16_t id;
  {
    LockedPeer peer;
    peer->indicating = peer->connected();
    if (!peer->indicating) return false;
    ++peer->sendSequence;
    id = peer->connectionId;
  }
  return indicateFrame(id, frame, size);
}

struct Input {
  Link current;
  bool failed;
  bool waitingForConfirmation;
  size_t pending, peak, limit;
  uint8_t bytes[maxFrameBytes];

  Input() {
    LockedPeer peer;
    current = peer->state;
    failed = peer->invalid;
    waitingForConfirmation = peer->indicating;
    pending = peer->mailbox.pending.take(bytes, sizeof(bytes));
    peak = peer->mailbox.peak;
    limit = peer->mailbox.limit;
  }
};

void closeConnection() {
  uint16_t id;
  {
    LockedPeer peer;
    if (!peer->beginClosing()) return;
    id = peer->connectionId;
  }
  disconnectPeer(id);
}

void resetConnection() {
#ifdef D5_LEGACY_COMPAT
  legacy::reset();
#endif
  resetSession();
  initialized = false;
  LockedPeer()->reset();
  advertise();
}
}

void serviceConnection() {
  delay(2);
  const Input input;
  if (input.current == Link::Reset) {
    resetConnection();
    return;
  }
  access_v2::service(input.current == Link::Waiting);
  if (input.current != Link::Connected) return;
#ifdef D5_LEGACY_COMPAT
  if (legacy::service()) return;
#endif
  if (!initialized) {
    started = millis();
    initialized = beginSession() == 0;
  }
  if (sessionExpired(started, millis()) || !initialized || input.failed) {
    closeConnection();
    return;
  }
  if (input.pending) {
    if (!advanceTLS(input.bytes, input.pending)) {
      closeConnection();
      return;
    }
    if (replied())
      Serial.printf("Input peak=%u limit=%u\n", unsigned(input.peak), unsigned(input.limit));
  }
  if (!input.waitingForConfirmation && hasOutput() && !sendNext(input.limit)) closeConnection();
}
}
