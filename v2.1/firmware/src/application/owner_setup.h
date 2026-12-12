#pragma once
#include "access_registry.h"

namespace access_v2 {
class Setup {
 public:
  bool stage(Registry& registry, const Device& owner, const Id& nextVerifier,
             const Id* previousVerifier, const RequestId& request, uint32_t now);
  const Device* pending(uint32_t now);
  Result prove(Registry& registry, const Id& gate, const Id& actor, uint32_t now);
  void cancel();
  bool takeCommitted() {
    bool value = committed_;
    committed_ = false;
    return value;
  }

 private:
  Device owner_{};
  Id next_{}, previous_{};
  RequestId request_{};
  Revision revision_ = 0;
  uint32_t started_ = 0;
  bool committed_ = false;
  bool active_ = false;
  bool recovery_ = false;
};
}
