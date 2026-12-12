#pragma once
#include <Arduino.h>
#include <esp_heap_caps.h>
#include "tls_session.h"
#include "link_lifecycle.h"
#include "controller.h"

SET_LOOP_TASK_STACK_SIZE(16384)

namespace transport {
void setupBluetooth();
#ifdef D5_LEGACY_COMPAT
bool serviceLegacy();
void resetLegacy();
#endif
void advertise();
void disconnectPeer(uint16_t id);
bool indicateFrame(uint16_t id, uint8_t* bytes, size_t size);

void requireSuccess(int result) {
  if (result == 0) return;
  Serial.printf("Bench initialization stopped (%d)\n", result);
  for (;;) delay(1000);
}

uint32_t started = 0;

void measure(const char* event) {
  Serial.printf("%s elapsed_ms=%lu free=%u min_free=%u largest=%u stack_min=%u\n", event,
                static_cast<unsigned long>(millis() - started), ESP.getFreeHeap(),
                ESP.getMinFreeHeap(), heap_caps_get_largest_free_block(MALLOC_CAP_8BIT),
                static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)));
}

void rejected(const char* reason, int result) {
  Serial.printf("%s (%d)\n", reason, result);
}

portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
PeerLink peerLink;

bool acceptPeer(uint16_t id) {
  portENTER_CRITICAL(&lock);
  bool accept = peerLink.acceptPeer(id);
  portEXIT_CRITICAL(&lock);
  return accept;
}

void releasePeer(uint16_t id) {
  portENTER_CRITICAL(&lock);
  peerLink.releasePeer(id);
  portEXIT_CRITICAL(&lock);
}

void updateMTU(uint16_t id, uint16_t mtu) {
  portENTER_CRITICAL(&lock);
  peerLink.updateMTU(id, mtu);
  portEXIT_CRITICAL(&lock);
}

bool receiveFrame(uint16_t id, const uint8_t* bytes, size_t size) {
  portENTER_CRITICAL(&lock);
  bool accepted = peerLink.receiveFrame(id, bytes, size);
  portEXIT_CRITICAL(&lock);
  return accepted;
}

void completeIndication(uint16_t id, bool success) {
  portENTER_CRITICAL(&lock);
  peerLink.completeIndication(id, success);
  portEXIT_CRITICAL(&lock);
}

bool initialized = false;

bool sendNext(size_t limit) {
  if (!peerLink.sendSequence || limit < 20 || limit > maxFrameBytes) return false;
  uint8_t frame[maxFrameBytes];
  frame[0] = peerLink.sendSequence >> 8;
  frame[1] = peerLink.sendSequence & 0xff;
  size_t size = 2 + outgoing.take(frame + 2, limit - 2);
  portENTER_CRITICAL(&lock);
  bool active = peerLink.state == Link::Connected && !peerLink.invalid;
  peerLink.indicating = active;
  portEXIT_CRITICAL(&lock);
  if (!active) return false;
  ++peerLink.sendSequence;
  return indicateFrame(peerLink.connectionId, frame, size);
}

void serviceConnection() {
  delay(2);
  uint8_t input[maxFrameBytes];
  portENTER_CRITICAL(&lock);
  Link current = peerLink.state;
  bool failed = peerLink.invalid;
  bool waitingForConfirmation = peerLink.indicating;
  size_t pending = peerLink.mailbox.pending.take(input, sizeof(input));
  size_t peak = peerLink.mailbox.peak;
  size_t limit = peerLink.mailbox.limit;
  portEXIT_CRITICAL(&lock);

  if (current == Link::Reset) {
#ifdef D5_LEGACY_COMPAT
    resetLegacy();
#endif
    resetSession();
    initialized = false;
    portENTER_CRITICAL(&lock);
    peerLink.reset();
    portEXIT_CRITICAL(&lock);
    advertise();
    return;
  }
  access_v2::service(current == Link::Waiting);
  if (current != Link::Connected) return;
#ifdef D5_LEGACY_COMPAT
  if (serviceLegacy()) return;
#endif
  if (!initialized) {
    started = millis();
    initialized = beginSession() == 0;
    if (!initialized) failed = true;
  }
  if (sessionExpired(started, millis())) failed = true;
  if (!failed && pending) {
    failed = !advanceTLS(input, pending);
    if (!failed && stage == Stage::Replied)
      Serial.printf("Input peak=%u limit=%u\n", unsigned(peak), unsigned(limit));
  }
  if (!failed && !waitingForConfirmation && outgoing.used) failed = !sendNext(limit);
  if (failed) {
    portENTER_CRITICAL(&lock);
    bool disconnect = peerLink.beginClosing();
    portEXIT_CRITICAL(&lock);
    if (disconnect) disconnectPeer(peerLink.connectionId);
  }
}
}
