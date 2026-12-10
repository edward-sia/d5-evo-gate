#ifdef D5_INACTIVE_FALLBACK
#include <Arduino.h>
#include <driver/gpio.h>

// Dedicated recovery slot for the active-high GPIO23 installation.
// No BLE, movement commands, provisioning or gate registry access.
void setup() {
  const bool configured = gpio_set_level(GPIO_NUM_23, 0) == ESP_OK &&
                          gpio_set_direction(GPIO_NUM_23, GPIO_MODE_INPUT_OUTPUT) == ESP_OK;
  Serial.begin(115200);
  Serial.println("Newhaven inactive fallback. USB service required.");
  Serial.println(configured && !gpio_get_level(GPIO_NUM_23)
      ? "GPIO23 sampled low" : "GPIO23 fault. Keep gate disconnected.");
}

void loop() {
  delay(1000);
}
#endif

