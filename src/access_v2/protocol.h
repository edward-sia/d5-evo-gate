#pragma once
#include "access_registry.h"

namespace access_v2 {
// One framed operation per authenticated connection. List replies fit four
// maximum-length rows. The largest request is one certificate and two labels.
constexpr size_t requestLimit = 2 + 54 + 2 + kMaxDer + 1 + kMaxLabel + 1 + kMaxUnit;
constexpr size_t responseLimit = 2 + 33 + 3 + 4 * (32 + 1 + 4 + 1 + kMaxLabel + 1 + kMaxUnit);

struct Output {
  virtual ~Output() = default;
  // Off unless the firmware has a working, configured shared-access path.
  virtual bool legacyConfigured() const { return false; }
  virtual bool ready() = 0;
  virtual bool pulse() = 0;
};

bool decodeDevice(const uint8_t* der, size_t size, Device& device);
bool hashBytes(const uint8_t* data, size_t size, Id& result);

// Local setup is deliberately volatile. A pending owner must authenticate and
// request status before the deadline. A reboot discards the pending selection.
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

// Parses a mutable USB line. The caller wipes its buffer after every attempt.
bool stageSelection(char* line, Registry& registry, Setup& setup, const Id& expectedGate,
                    const RequestId& request, uint32_t now);

// Returns zero when the frame is too short to identify safely. Otherwise
// returns the complete framed response size. Caller supplies responseLimit bytes.
size_t dispatch(Registry& registry, Setup& setup, Output& output, const Id& gate,
                const Id& actor, uint32_t now, const uint8_t* frame, size_t size,
                uint8_t* response);
}  // namespace access_v2
