#include "roster.h"

#include <limits>

namespace gate_access {
namespace {

Roster::Change result(Status status, bool changed = false) {
  Roster::Change change;
  change.status = status;
  change.changed = changed;
  return change;
}

}  // namespace

int Roster::indexOf(const DeviceId& id) const {
  for (size_t i = 0; i < tenantCount_; ++i) {
    if (tenants_[i].device.id == id) return static_cast<int>(i);
  }
  return -1;
}

Role Roster::role(const DeviceId& id) const {
  if (!provisioned() || isZero(id)) return Role::None;
  if (id == owner_.id) return Role::Owner;
  const int index = indexOf(id);
  if (index < 0) return Role::None;
  return tenants_[index].enabled ? Role::Tenant : Role::Disabled;
}

bool Roster::mayOpenPedestrian(const DeviceId& id) const {
  const Role r = role(id);
  return r == Role::Owner || r == Role::Tenant;
}

bool Roster::isConsistent() const {
  if (!provisioned()) return tenantCount_ == 0;
  if (!isValidDevice(owner_) || tenantCount_ > kMaxTenants) return false;
  for (size_t i = 0; i < tenantCount_; ++i) {
    const DeviceId& id = tenants_[i].device.id;
    if (!isValidDevice(tenants_[i].device) || id == owner_.id || indexOf(id) != static_cast<int>(i)) {
      return false;
    }
  }
  return true;
}

bool Roster::hasRevisionLeft() const {
  return revision_ < std::numeric_limits<Revision>::max();
}

Roster::Change Roster::applied() {
  ++revision_;
  return result(Status::Ok, true);
}

Roster::Change Roster::provision(const Device& owner) {
  if (provisioned()) return result(Status::Denied);
  if (!isValidDevice(owner)) return result(Status::Invalid);
  owner_ = owner;
  return applied();
}

Roster::Change Roster::grant(const DeviceId& actor, const Device& device) {
  if (role(actor) != Role::Owner) return result(Status::Denied);
  if (!isValidDevice(device) || device.id == owner_.id) return result(Status::Invalid);

  const int index = indexOf(device.id);
  if (index >= 0 && sameDevice(tenants_[index].device, device)) return result(Status::Ok);
  if (!hasRevisionLeft()) return result(Status::Full);
  if (index >= 0) {
    tenants_[index].device = device;
    return applied();
  }
  if (tenantCount_ == kMaxTenants) return result(Status::Full);
  tenants_[tenantCount_].device = device;
  tenants_[tenantCount_].enabled = true;
  ++tenantCount_;
  return applied();
}

Roster::Change Roster::revoke(const DeviceId& actor, const DeviceId& target) {
  if (role(actor) != Role::Owner) return result(Status::Denied);
  if (target == owner_.id) return result(Status::Invalid);

  const int index = indexOf(target);
  if (index < 0) return result(Status::Ok);
  if (!hasRevisionLeft()) return result(Status::Full);
  for (size_t i = static_cast<size_t>(index); i + 1 < tenantCount_; ++i) tenants_[i] = tenants_[i + 1];
  --tenantCount_;
  tenants_[tenantCount_] = Tenant();
  return applied();
}

Roster::Change Roster::setEnabled(const DeviceId& actor, const DeviceId& target, bool enabled) {
  if (role(actor) != Role::Owner) return result(Status::Denied);
  if (target == owner_.id) return result(Status::Invalid);

  const int index = indexOf(target);
  if (index < 0) return result(Status::NotFound);
  if (tenants_[index].enabled == enabled) return result(Status::Ok);
  if (!hasRevisionLeft()) return result(Status::Full);
  tenants_[index].enabled = enabled;
  return applied();
}

void Roster::clear() {
  revision_ = 0;
  owner_ = Device();
  for (Tenant& tenant : tenants_) tenant = Tenant();
  tenantCount_ = 0;
}

}  // namespace gate_access
