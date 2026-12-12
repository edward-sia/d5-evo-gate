#include <access_registry.h>

#include <limits>

namespace access_v2 {
uint64_t Registry::pedToken(const Id& actor) const {
  const Device* member = device(actor);
  if (!member || !member->enabled) return 0;
  uint32_t consumed = 0;
  for (const auto& entry : history_) {
    if (entry.generation == member->generation) {
      consumed = entry.consumed;
      break;
    }
  }
  if (consumed == std::numeric_limits<uint32_t>::max()) return 0;
  return (uint64_t(member->generation) << 32) | (consumed + 1);
}

Result Registry::acceptPed(const Id& actor, const RequestId& request, uint64_t token) {
  if (!ready_) return {Status::Storage, 0};
  const Device* member = device(actor);
  if (!member || !member->enabled) return {Status::Denied, 0};
  if (request == RequestId{}) return {Status::Invalid, state_.revision};
  const uint64_t expected = pedToken(actor);
  if (!expected || uint32_t(expected) == std::numeric_limits<uint32_t>::max())
    return {Status::Full, state_.revision};
  if (token != expected) return {Status::Conflict, state_.revision};

  PedHistory* selected = nullptr;
  for (auto& entry : history_) {
    if (entry.generation == member->generation) {
      if (entry.last == request) return {Status::Conflict, state_.revision};
      selected = &entry;
      break;
    }
    if (!selected && !findGeneration(state_, entry.generation)) selected = &entry;
  }
  if (!selected) return {Status::Full, state_.revision};
  selected->generation = member->generation;
  selected->consumed = uint32_t(token);
  selected->last = request;
  return persist(true);
}
}
