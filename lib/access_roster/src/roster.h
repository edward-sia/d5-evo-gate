#pragma once

#include "device.h"

namespace gate_access {

class Roster;
bool decodeRoster(const uint8_t* bytes, size_t size, Roster& out);

// The phones that may use the gate: one Owner and up to kMaxTenants tenants.
//
// Rules:
// - Nobody has a role until the Owner is set up.
// - Only the Owner can grant, remove, enable or disable tenants.
// - The Owner is always enabled and cannot be removed here. Erasing the roster
//   over USB is the only way to replace the Owner.
// - Device IDs are unique across the Owner and all tenants.
// - Repeating a request that already holds returns Ok with `changed` false.
//   A phone can resend a request after a lost reply without side effects.
//
// This class does no I/O. AccessRegistry saves it after each change.
// It is about 14 KiB, so keep it in static storage on the ESP32.
class Roster {
 public:
  struct Change {
    Status status;
    bool changed;
  };

  bool provisioned() const { return revision_ != 0; }
  Revision revision() const { return revision_; }
  const Device& owner() const { return owner_; }
  size_t tenantCount() const { return tenantCount_; }
  const Tenant& tenant(size_t index) const { return tenants_[index]; }

  Role role(const DeviceId& id) const;
  bool mayOpenPedestrian(const DeviceId& id) const;

  // True when every rule above holds. Used to check decoded data.
  bool isConsistent() const;

  Change provision(const Device& owner);

  // Adds the device as an enabled tenant. If the ID is already a tenant, the
  // stored certificate, label and unit are replaced and the enabled flag stays.
  Change grant(const DeviceId& actor, const Device& device);

  // Removing a device that is not on the roster returns Ok unchanged.
  Change revoke(const DeviceId& actor, const DeviceId& target);

  Change setEnabled(const DeviceId& actor, const DeviceId& target, bool enabled);

  // Forgets every device. Only local USB service should reach this.
  void clear();

 private:
  friend bool decodeRoster(const uint8_t* bytes, size_t size, Roster& out);

  int indexOf(const DeviceId& id) const;  // -1 when absent.
  bool hasRevisionLeft() const;
  Change applied();

  Revision revision_ = 0;
  Device owner_{};
  Tenant tenants_[kMaxTenants]{};
  uint8_t tenantCount_ = 0;
};

}  // namespace gate_access
