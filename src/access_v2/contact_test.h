#pragma once
// Temporary detached bench only. GPIO27 and GND go only to an independently
// verified, isolated dry contact. No input here can trigger a command.
#ifdef D5_BENCH_CONTACT
#ifndef D5_ENABLE_PED_OUTPUT
#error Contact timing requires the detached physical-output bench
#endif
namespace contact_test {
constexpr gpio_num_t pin = GPIO_NUM_27;
struct Edge { int64_t at; bool closed; };
constexpr unsigned capacity = 32;
Edge events[capacity]{};
unsigned head = 0, count = 0;
bool overflow = false;
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;

void onEdge(void*) {
  const Edge e{esp_timer_get_time(), gpio_get_level(pin) == 0};
  portENTER_CRITICAL_ISR(&lock);
  if (count < capacity) events[(head + count++) % capacity] = e;
  else overflow = true;
  portEXIT_CRITICAL_ISR(&lock);
}

bool begin() {
  gpio_config_t config{};
  config.pin_bit_mask = 1ULL << pin;
  config.mode = GPIO_MODE_INPUT;
  config.pull_up_en = GPIO_PULLUP_ENABLE;
  config.intr_type = GPIO_INTR_ANYEDGE;
  if (gpio_config(&config) != ESP_OK) return false;
  const esp_err_t installed = gpio_install_isr_service(0);
  if (installed != ESP_OK && installed != ESP_ERR_INVALID_STATE) return false;
  if (gpio_isr_handler_add(pin, onEdge, nullptr) != ESP_OK) return false;
  Serial.printf("BENCH ONLY GPIO27 initial=%s\n", gpio_get_level(pin) ? "open" : "closed");
  return gpio_get_level(pin) != 0;
}

void report() {
  Edge e{};
  portENTER_CRITICAL(&lock);
  const bool missed = overflow;
  overflow = false;
  const bool have = count != 0;
  if (have) {
    e = events[head];
    head = (head + 1) % capacity;
    --count;
  }
  portEXIT_CRITICAL(&lock);
  if (missed) Serial.println("CONTACT overflow, timing inconclusive");
  if (have) Serial.printf("CONTACT %s at_us=%lld\n", e.closed ? "closed" : "open", (long long)e.at);
}
}
#endif
