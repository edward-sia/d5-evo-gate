#pragma once
#include "transport/link_lifecycle.h"

namespace transport {
class LockedPeer {
 public:
  LockedPeer();
  ~LockedPeer();
  LockedPeer(const LockedPeer&) = delete;
  LockedPeer& operator=(const LockedPeer&) = delete;
  PeerLink* operator->() const;
};

bool connected();
void serviceConnection();
}
