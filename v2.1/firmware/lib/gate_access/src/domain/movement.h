#pragma once

#include "domain/registry_state.h"

namespace access_v2 {
uint64_t nextToken(const State& state, const History& history, const Id& actor);
Status reserveMovement(const State& state, History& history, const Id& actor,
                       const RequestId& request, uint64_t token);
}
