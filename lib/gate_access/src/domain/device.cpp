#include "domain/device.h"

#include <string.h>

namespace gate_access {

bool Device::create(const DeviceId& id, const char* label, const char* unit, Device& out) {
  out = Device();
  if (isZero(id) || !isValidLabel(label, kMaxLabelBytes, true) ||
      !isValidLabel(unit, kMaxUnitBytes, false)) {
    return false;
  }
  out.id_ = id;
  strcpy(out.label_, label);
  strcpy(out.unit_, unit);
  return true;
}

bool Device::operator==(const Device& other) const {
  return id_ == other.id_ && strcmp(label_, other.label_) == 0 && strcmp(unit_, other.unit_) == 0;
}

}  // namespace gate_access
