#include "domain/roster.h"

namespace gate_access {
namespace {

Change unchanged(Status status) { return Change{status, false}; }

Change changed() { return Change{Status::Ok, true}; }

}  // namespace

int Roster::indexOf(const DeviceId& id) const {
  for (size_t i = 0; i < tenantCount_; ++i) {
    if (tenants_[i].device.id() == id) return static_cast<int>(i);
  }
  return -1;
}

Role Roster::role(const DeviceId& id) const {
  if (!provisioned() || isZero(id)) return Role::None;
  if (id == owner_.id()) return Role::Owner;
  const int index = indexOf(id);
  if (index < 0) return Role::None;
  return tenants_[index].enabled ? Role::Tenant : Role::Disabled;
}

bool Roster::mayOpenPedestrian(const DeviceId& id) const {
  const Role r = role(id);
  return r == Role::Owner || r == Role::Tenant;
}

Change Roster::provision(const Device& owner) {
  if (provisioned()) return unchanged(Status::Denied);
  if (!owner.valid()) return unchanged(Status::Invalid);
  owner_ = owner;
  return changed();
}

Change Roster::grant(const DeviceId& actor, const Device& device) {
  if (role(actor) != Role::Owner) return unchanged(Status::Denied);
  if (!device.valid() || device.id() == owner_.id()) return unchanged(Status::Invalid);

  const int index = indexOf(device.id());
  if (index >= 0) {
    if (tenants_[index].device == device) return unchanged(Status::Ok);
    tenants_[index].device = device;
    return changed();
  }
  if (tenantCount_ == kMaxTenants) return unchanged(Status::Full);
  tenants_[tenantCount_].device = device;
  tenants_[tenantCount_].enabled = true;
  ++tenantCount_;
  return changed();
}

Change Roster::revoke(const DeviceId& actor, const DeviceId& target) {
  if (role(actor) != Role::Owner) return unchanged(Status::Denied);
  if (target == owner_.id()) return unchanged(Status::Invalid);

  const int index = indexOf(target);
  if (index < 0) return unchanged(Status::Ok);
  for (size_t i = static_cast<size_t>(index); i + 1 < tenantCount_; ++i) tenants_[i] = tenants_[i + 1];
  tenants_[--tenantCount_] = Tenant();
  return changed();
}

Change Roster::setEnabled(const DeviceId& actor, const DeviceId& target, bool enabled) {
  if (role(actor) != Role::Owner) return unchanged(Status::Denied);
  if (target == owner_.id()) return unchanged(Status::Invalid);

  const int index = indexOf(target);
  if (index < 0) return unchanged(Status::NotFound);
  if (tenants_[index].enabled == enabled) return unchanged(Status::Ok);
  tenants_[index].enabled = enabled;
  return changed();
}

}  // namespace gate_access
