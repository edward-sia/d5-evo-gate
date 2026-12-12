#pragma once

#if __has_include("app_config_local.h")
#include "app_config_local.h"
#endif

#if defined(D5_EXPANDED_PED) && (!defined(D5_ENABLE_PED_OUTPUT) || defined(D5_LEGACY_COMPAT))
#error Expanded service must be standard PED only
#endif

#ifndef D5_EVO_RELAY_PIN
#define D5_EVO_RELAY_PIN 23
#endif

#ifndef D5_EVO_RELAY_ACTIVE_LEVEL
#define D5_EVO_RELAY_ACTIVE_LEVEL 1
#endif

#ifndef D5_EVO_RELAY_PULSE_MS
#define D5_EVO_RELAY_PULSE_MS 500UL
#endif

#ifndef D5_EVO_COOLDOWN_MS
#define D5_EVO_COOLDOWN_MS 5000UL
#endif

namespace AppConfig {
constexpr int kRelayPin = D5_EVO_RELAY_PIN;
constexpr int kRelayActiveLevel = D5_EVO_RELAY_ACTIVE_LEVEL;
constexpr unsigned long kRelayPulseMs = D5_EVO_RELAY_PULSE_MS;
constexpr unsigned long kCooldownMs = D5_EVO_COOLDOWN_MS;
}
