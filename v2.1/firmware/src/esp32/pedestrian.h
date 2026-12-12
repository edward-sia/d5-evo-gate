#pragma once
#include <Arduino.h>
#include <esp_timer.h>
#ifdef D5_ENABLE_PED_OUTPUT
#include <esp32-hal-rmt.h>
#include <driver/gpio.h>
#include "pulse_monitor.h"
#endif
#include "cooldown.h"
#include "protocol.h"

#ifdef D5_LEGACY_COMPAT
#include "legacy.h"
#include "legacy_config.h"
#endif

namespace transport {
void requireSuccess(int result);
}

namespace access_v2 {
bool connected();

class Pedestrian final : public Output {
 public:
  void begin() {
    cooldown_.restart(esp_timer_get_time());
#ifdef D5_ENABLE_PED_OUTPUT
    static_assert(AppConfig::kRelayPin == 23 && AppConfig::kRelayActiveLevel == HIGH,
                  "The physical pilot is wired for active-high GPIO23");
    static_assert(AppConfig::kRelayPulseMs == 500 && AppConfig::kCooldownMs == 5000,
                  "Revalidate timing before changing the physical pilot");
    if (gpio_set_level(GPIO_NUM_23, 0) != ESP_OK) transport::requireSuccess(-21);
    pinMode(AppConfig::kRelayPin, OUTPUT);
    digitalWrite(AppConfig::kRelayPin, LOW);
    for (auto& symbol : pulse_) {
      symbol.duration0 = symbol.duration1 = 25000;
      symbol.level0 = symbol.level1 = 1;
    }
    if (!rmtInit(AppConfig::kRelayPin, RMT_TX_MODE, RMT_MEM_NUM_BLOCKS_1, 1000000) ||
        !rmtSetEOT(AppConfig::kRelayPin, LOW)) transport::requireSuccess(-20);
    if (gpio_input_enable(GPIO_NUM_23) != ESP_OK || gpio_get_level(GPIO_NUM_23))
      transport::requireSuccess(-22);
    Serial.println("Physical PED output enabled");
    Serial.println("GPIO23 sampled low. Active high, 500 ms, cooldown 5000 ms.");
#else
    Serial.println("Isolated controller, simulated PED only");
#endif
  }

#ifdef D5_LEGACY_COMPAT
  bool legacyConfigured() const override {
    return LegacySession::configured(D5_LEGACY_PHRASE);
  }
#endif

#ifdef D5_ENABLE_PED_OUTPUT
  void sample() {
    const int64_t before = esp_timer_get_time();
    const bool high = gpio_get_level(GPIO_NUM_23);
    const auto event = monitor_.sample(before, high, esp_timer_get_time());
    switch (event) {
      case PulseMonitor::Inconclusive:
        Serial.println("GPIO23 timing inconclusive");
        [[fallthrough]];
      case PulseMonitor::Ended:
        Serial.printf("GPIO23 high interval us min=%lld max=%lld, now low\n",
                      (long long)monitor_.minimum(), (long long)monitor_.maximum());
        break;
      case PulseMonitor::Fault:
        Serial.println("GPIO23 timing or idle fault. PED inhibited until reset.");
        break;
      default: break;
    }
  }
#endif

  bool ready() override {
#ifdef D5_ENABLE_PED_OUTPUT
    sample();
    if (!monitor_.idle() || !rmtTransmitCompleted(AppConfig::kRelayPin)) return false;
#endif
    return connected() && cooldown_.ready(esp_timer_get_time());
  }

  bool pulse() override {
    if (!ready()) return false;
#ifdef D5_ENABLE_PED_OUTPUT
    const int64_t start = esp_timer_get_time();
    if (!rmtWriteAsync(AppConfig::kRelayPin, pulse_, RMT_SYMBOLS_OF(pulse_))) {
      monitor_.fail();
      Serial.println("GPIO23 transmission fault. PED inhibited until reset.");
      return false;
    }
    monitor_.start(start);
    sample();
#else
    Serial.println("Simulated PED accepted");
#endif
    cooldown_.restart(esp_timer_get_time());
    return true;
  }

 private:
  Cooldown cooldown_;
#ifdef D5_ENABLE_PED_OUTPUT
  PulseMonitor monitor_;
  rmt_data_t pulse_[10]{};
#endif
};

}
