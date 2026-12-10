#pragma once
#ifdef D5_NATIVE_RADIO
#include "native_io.h"
#else
#include <Arduino.h>
#endif
#include <esp_heap_caps.h>
#include "tls_session.h"

// TLS runs on the loop task. Report remaining stack at each handshake.
#ifndef D5_NATIVE_RADIO
SET_LOOP_TASK_STACK_SIZE(16384)
#endif

namespace bench {
// Each SDK supplies only its GATT adapter. The loop owns TLS and waits for
// one indication completion before removing the next frame from the queue.
void setupBluetooth();
#ifdef D5_LEGACY_COMPAT
bool serviceLegacy();
void resetLegacy();
#endif
void advertise();
void disconnectPeer(uint16_t id);
bool indicateFrame(uint16_t id, uint8_t* bytes, size_t size);

#ifdef D5_ACCESS_V2
// One command per connection. Bound even a continuously busy session.
constexpr uint32_t maxSessionMs = 60000;
#else
constexpr uint32_t maxSessionMs = 90000;
#endif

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

// The Bluetooth task exchanges short frames under a lock. Only the Arduino
// loop owns TLS state. Advertising resumes after the old session is freed.
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
Mailbox mailbox;
uint16_t sendSequence = 1;
size_t peerLimit = 20;
bool indicating = false;
enum class Link { Waiting, Connected, Closing, Reset };
Link linkState = Link::Waiting;
uint16_t connectionId = 0;
bool invalid = false;

bool acceptPeer(uint16_t id) {
  portENTER_CRITICAL(&lock);
  bool accept = linkState == Link::Waiting;
  if (accept) {
    connectionId = id;
    linkState = Link::Connected;
  }
  portEXIT_CRITICAL(&lock);
  return accept;
}

void releasePeer(uint16_t id) {
  portENTER_CRITICAL(&lock);
  if (id == connectionId && linkState != Link::Waiting) linkState = Link::Reset;
  portEXIT_CRITICAL(&lock);
}

void updateMTU(uint16_t id, uint16_t mtu) {
  portENTER_CRITICAL(&lock);
  if (linkState == Link::Connected && id == connectionId && mtu >= 23) peerLimit = mtu - 3;
  portEXIT_CRITICAL(&lock);
}

bool receiveFrame(uint16_t id, const uint8_t* bytes, size_t size) {
  portENTER_CRITICAL(&lock);
  bool active = linkState == Link::Connected && id == connectionId && !invalid;
  bool accepted = active && bytes && mailbox.submit(bytes, size) && mailbox.limit <= peerLimit;
  if (active && !accepted) invalid = true;
  portEXIT_CRITICAL(&lock);
  return accepted;
}

void completeIndication(uint16_t id, bool success) {
  portENTER_CRITICAL(&lock);
  if (linkState == Link::Connected && id == connectionId && indicating) {
    if (!success) invalid = true;
    indicating = false;
  }
  portEXIT_CRITICAL(&lock);
}

bool initialized = false;

bool sendNext(size_t limit) {
  if (!sendSequence || limit < 20 || limit > maxFrameBytes) return false;
  uint8_t frame[maxFrameBytes];
  frame[0] = sendSequence >> 8;
  frame[1] = sendSequence & 0xff;
  size_t size = 2 + outgoing.take(frame + 2, limit - 2);
  portENTER_CRITICAL(&lock);
  bool active = linkState == Link::Connected && !invalid;
  indicating = active;
  portEXIT_CRITICAL(&lock);
  if (!active) return false;
  ++sendSequence;
  return indicateFrame(connectionId, frame, size);
}
}  // namespace bench

using namespace bench;

void setup() {
  Serial.begin(115200);
#ifdef D5_ACCESS_V2
  access_v2::initializeOutput();
#endif
  configureTLS();
#ifdef D5_ACCESS_V2
  access_v2::initialize(certificate);
#endif
  setupBluetooth();
#ifdef D5_ACCESS_V2
  Serial.println("D5 device access ready");
#else
  Serial.println("D5 transport bench ready");
#endif
}

void loop() {
  delay(2);
  uint8_t input[maxFrameBytes];
  portENTER_CRITICAL(&lock);
  Link current = linkState;
  bool failed = invalid;
  bool waitingForConfirmation = indicating;
  size_t pending = mailbox.pending.take(input, sizeof(input));
  size_t peak = mailbox.peak;
  size_t limit = mailbox.limit;
  portEXIT_CRITICAL(&lock);

  if (current == Link::Reset) {
#ifdef D5_LEGACY_COMPAT
    resetLegacy();
#endif
    resetSession();
    initialized = false;
    portENTER_CRITICAL(&lock);
    mailbox.reset();
    peerLimit = 20;
    sendSequence = 1;
    invalid = false;
    indicating = false;
    linkState = Link::Waiting;
    portEXIT_CRITICAL(&lock);
    advertise();
    return;
  }
#ifdef D5_ACCESS_V2
  access_v2::service(current == Link::Waiting);
#endif
  if (current != Link::Connected) return;
#ifdef D5_LEGACY_COMPAT
  if (serviceLegacy()) return;
#endif
  if (!initialized) {
    started = millis();
    initialized = beginSession() == 0;
    if (!initialized) failed = true;
  }
  if (millis() - started >= maxSessionMs) failed = true;
  if (!failed && pending) {
    failed = !advanceTLS(input, pending);
    if (!failed && stage == Stage::Replied)
      Serial.printf("Input peak=%u limit=%u\n", unsigned(peak), unsigned(limit));
  }
  if (!failed && !waitingForConfirmation && outgoing.used) failed = !sendNext(limit);
  if (failed) {
    portENTER_CRITICAL(&lock);
    bool disconnect = linkState == Link::Connected;
    if (disconnect) linkState = Link::Closing;
    portEXIT_CRITICAL(&lock);
    if (disconnect) disconnectPeer(connectionId);
  }
}
