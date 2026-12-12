#pragma once

#include <stddef.h>

#include "domain/device.h"
#include "domain/role.h"
#include "domain/status.h"

namespace gate_access {

constexpr size_t kMaxTenants = 16;

struct Tenant {
  Device device;
  bool enabled = false;
};

struct Change {
  Status status;
  bool changed;
};

class Roster {
 public:
  bool provisioned() const { return owner_.valid(); }
  const Device& owner() const { return owner_; }
  size_t tenantCount() const { return tenantCount_; }
  const Tenant& tenant(size_t index) const { return tenants_[index]; }

  Role role(const DeviceId& id) const;
  bool mayOpenPedestrian(const DeviceId& id) const;

  Change provision(const Device& owner);
  Change grant(const DeviceId& actor, const Device& device);
  Change revoke(const DeviceId& actor, const DeviceId& target);
  Change setEnabled(const DeviceId& actor, const DeviceId& target, bool enabled);

 private:
  int indexOf(const DeviceId& id) const;

  Device owner_;
  Tenant tenants_[kMaxTenants];
  size_t tenantCount_ = 0;
};

}  // namespace gate_access
