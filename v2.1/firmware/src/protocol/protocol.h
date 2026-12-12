#pragma once
#include "application/owner_setup.h"
#include "application/output.h"
#include "identity.h"

namespace access_v2 {
constexpr size_t requestLimit = 2 + 54 + 2 + kMaxDer + 1 + kMaxLabel + 1 + kMaxUnit;
constexpr size_t responseLimit = 2 + 33 + 3 + 4 * (32 + 1 + 4 + 1 + kMaxLabel + 1 + kMaxUnit);

bool stageSelection(char* line, Registry& registry, Setup& setup, const Id& expectedGate,
                    const RequestId& request, uint32_t now);

size_t dispatch(Registry& registry, Setup& setup, Output& output, const Id& gate,
                const Id& actor, uint32_t now, const uint8_t* frame, size_t size,
                uint8_t* response);
}
