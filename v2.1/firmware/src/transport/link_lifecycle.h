#pragma once
#include "mailbox.h"

namespace transport {
constexpr uint32_t maxSessionMs = 60000;

inline bool sessionExpired(uint32_t started, uint32_t now) {
  return uint32_t(now - started) >= maxSessionMs;
}

enum class Link { Waiting, Connected, Closing, Reset };

struct PeerLink {
  Mailbox mailbox;
  uint16_t sendSequence = 1;
  size_t peerLimit = 20;
  bool indicating = false;
  Link state = Link::Waiting;
  uint16_t connectionId = 0;
  bool invalid = false;

  bool connected() const { return state == Link::Connected && !invalid; }

  bool acceptPeer(uint16_t id) {
    if (state != Link::Waiting) return false;
    connectionId = id;
    state = Link::Connected;
    return true;
  }

  void releasePeer(uint16_t id) {
    if (id == connectionId && state != Link::Waiting) state = Link::Reset;
  }

  void updateMTU(uint16_t id, uint16_t mtu) {
    if (state == Link::Connected && id == connectionId && mtu >= 23) peerLimit = mtu - 3;
  }

  bool receiveFrame(uint16_t id, const uint8_t* bytes, size_t size) {
    if (state != Link::Connected || id != connectionId || invalid) return false;
    bool accepted = bytes && mailbox.submit(bytes, size) && mailbox.limit <= peerLimit;
    if (!accepted) invalid = true;
    return accepted;
  }

  void completeIndication(uint16_t id, bool success) {
    if (state == Link::Connected && id == connectionId && indicating) {
      if (!success) invalid = true;
      indicating = false;
    }
  }

  bool beginClosing() {
    if (state != Link::Connected) return false;
    state = Link::Closing;
    return true;
  }

  void reset() {
    mailbox.reset();
    peerLimit = 20;
    sendSequence = 1;
    invalid = false;
    indicating = false;
    state = Link::Waiting;
  }
};
}
