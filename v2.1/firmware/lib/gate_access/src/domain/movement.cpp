#include "domain/movement.h"

#include <limits>

namespace access_v2 {
uint64_t nextToken(const State& state, const History& history, const Id& actor) {
  const Device* member = findMember(state, actor);
  if (!member || !member->enabled) return 0;
  uint32_t consumed = 0;
  for (const auto& entry : history) {
    if (entry.generation == member->generation) {
      consumed = entry.consumed;
      break;
    }
  }
  if (consumed == std::numeric_limits<uint32_t>::max()) return 0;
  return (uint64_t(member->generation) << 32) | (consumed + 1);
}

Status reserveMovement(const State& state, History& history, const Id& actor,
                       const RequestId& request, uint64_t token) {
  const Device* member = findMember(state, actor);
  if (!member || !member->enabled) return Status::Denied;
  if (request == RequestId{}) return Status::Invalid;
  const uint64_t expected = nextToken(state, history, actor);
  if (!expected || uint32_t(expected) == std::numeric_limits<uint32_t>::max())
    return Status::Full;
  if (token != expected) return Status::Conflict;

  PedHistory* selected = nullptr;
  for (auto& entry : history) {
    if (entry.generation == member->generation) {
      if (entry.last == request) return Status::Conflict;
      selected = &entry;
      break;
    }
    if (!selected && !findGeneration(state, entry.generation)) selected = &entry;
  }
  if (!selected) return Status::Full;
  selected->generation = member->generation;
  selected->consumed = uint32_t(token);
  selected->last = request;
  return Status::Ok;
}
}
