#pragma once

#include "domain/device_id.h"
#include "domain/label.h"

namespace gate_access {

class Device {
 public:
  static bool create(const DeviceId& id, const char* label, const char* unit, Device& out);

  bool valid() const { return !isZero(id_); }
  const DeviceId& id() const { return id_; }
  const char* label() const { return label_; }
  const char* unit() const { return unit_; }

  bool operator==(const Device& other) const;
  bool operator!=(const Device& other) const { return !(*this == other); }

 private:
  DeviceId id_{};
  char label_[kMaxLabelBytes + 1]{};
  char unit_[kMaxUnitBytes + 1]{};
};

}  // namespace gate_access
