#pragma once

#if __has_include("app_config_local.h")
#include "app_config_local.h"
#endif

#ifdef D5_RADIO_BENCH
#error D5_RADIO_BENCH is not supported by the Bluetooth controller
#endif

#ifdef D5_BENCH_CONTACT
#error D5_BENCH_CONTACT is not supported by the Bluetooth controller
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

#ifdef D5_ENABLE_PED_OUTPUT
static_assert(AppConfig::kRelayPin == 23 && AppConfig::kRelayActiveLevel == 1,
              "The physical pilot is wired for active-high GPIO23");
static_assert(AppConfig::kRelayPulseMs == 500 && AppConfig::kCooldownMs == 5000,
              "Revalidate timing before changing the physical pilot");
#endif
