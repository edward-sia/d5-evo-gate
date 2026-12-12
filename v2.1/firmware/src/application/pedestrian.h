#pragma once
#include <access_registry.h>
#include "output.h"

namespace access_v2 {
inline Result requestPedestrian(Registry& registry, Output& output, const Id& actor, Role role,
                                const RequestId& request, uint64_t token, Revision revision) {
  if (!output.ready()) return {Status::Busy, revision};
  const Result reservation = registry.acceptPed(actor, request, token);
  if (reservation.status != Status::Ok) return reservation;
  if (registry.role(actor) != role || registry.pedToken(actor) != token + 1)
    return {Status::Denied, reservation.revision};
  if (!output.pulse()) return {Status::Busy, reservation.revision};
  return reservation;
}
}
