#include "domain/registry_state.h"

#include <algorithm>

namespace access_v2 {

bool sameVerifier(const Id& left, const Id& right) {
  volatile uint8_t difference = 0;
  for (size_t i = 0; i < left.size(); ++i) difference = uint8_t(difference | (left[i] ^ right[i]));
  return difference == 0;
}

bool validDevice(const Device& device) {
  return device.id != Id{} && device.derSize > 0 && device.derSize <= kMaxDer &&
         isValidLabel(device.label, kMaxLabel, true) &&
         isValidLabel(device.unit, kMaxUnit, false);
}

bool contains(const Id* list, size_t count, const Id& id) {
  return std::find(list, list + count, id) != list + count;
}

const Device* findMember(const State& s, const Id& id) {
  if (s.owner.id == id) return &s.owner;
  for (size_t i = 0; i < s.tenantCount; ++i)
    if (s.tenants[i].id == id) return &s.tenants[i];
  return nullptr;
}

const Device* findGeneration(const State& s, Revision generation) {
  if (s.owner.generation == generation) return &s.owner;
  for (size_t i = 0; i < s.tenantCount; ++i)
    if (s.tenants[i].generation == generation) return &s.tenants[i];
  return nullptr;
}
}
