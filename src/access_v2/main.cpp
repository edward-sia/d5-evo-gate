#include <Arduino.h>
#include <esp_timer.h>
#ifdef D5_ENABLE_PED_OUTPUT
#include <esp32-hal-rmt.h>
#include <driver/gpio.h>
#include "pulse_monitor.h"
#include "contact_test.h"
#endif
#include <esp_random.h>
#include <nvs_store.h>
#include "app_config.h"
#include "session.h"
#include "radio_policy.h"
#ifdef D5_RADIO_BENCH
#include "../../bench/coexist/radio.h"
#endif
#ifdef D5_LEGACY_COMPAT
#include "legacy.h"
#include "legacy_config.h"
#endif
#include "../../bench/modern/src/gatt.h"

namespace access_v2 {
namespace {
bool connected() {
  portENTER_CRITICAL(&bench::lock);
  const bool live = bench::linkState == bench::Link::Connected && !bench::invalid;
  portEXIT_CRITICAL(&bench::lock);
  return live;
}

class Pedestrian final : public Output {
 public:
  void begin() {
    // Apply the full cooldown after reset, including a reset during a pulse.
    nextAllowed_ = esp_timer_get_time() + AppConfig::kCooldownMs * 1000ULL;
#ifdef D5_ENABLE_PED_OUTPUT
    static_assert(AppConfig::kRelayPin == 23 && AppConfig::kRelayActiveLevel == HIGH,
                  "The physical pilot is wired for active-high GPIO23");
    static_assert(AppConfig::kRelayPulseMs == 500 && AppConfig::kCooldownMs == 5000,
                  "Revalidate timing before changing the physical pilot");
    // Preload the inactive latch before enabling the output driver.
    if (gpio_set_level(GPIO_NUM_23, 0) != ESP_OK) bench::requireSuccess(-21);
    pinMode(AppConfig::kRelayPin, OUTPUT);
    digitalWrite(AppConfig::kRelayPin, LOW);
    // All ten symbols fit in hardware at once. Each half lasts 25,000 ticks
    // at 1 MHz. The peripheral returns low even while the CPU is busy.
    for (auto& symbol : pulse_) {
      symbol.duration0 = symbol.duration1 = 25000;
      symbol.level0 = symbol.level1 = 1;
    }
    if (!rmtInit(AppConfig::kRelayPin, RMT_TX_MODE, RMT_MEM_NUM_BLOCKS_1, 1000000) ||
        !rmtSetEOT(AppConfig::kRelayPin, LOW)) bench::requireSuccess(-20);
    if (gpio_input_enable(GPIO_NUM_23) != ESP_OK || gpio_get_level(GPIO_NUM_23))
      bench::requireSuccess(-22);
#ifdef D5_BENCH_CONTACT
    if (!contact_test::begin()) bench::requireSuccess(-23);
#endif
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
    return connected() && esp_timer_get_time() >= nextAllowed_;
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
    nextAllowed_ = esp_timer_get_time() + AppConfig::kCooldownMs * 1000ULL;
    return true;
  }

 private:
  int64_t nextAllowed_ = 0;
#ifdef D5_ENABLE_PED_OUTPUT
  PulseMonitor monitor_;
  rmt_data_t pulse_[10]{};
#endif
};

NvsStore storage;
Registry registry(storage);
Pedestrian output;
Authority authority(registry, output);

// USB is the local setup channel. Only a complete line received while idle can
// stage an identity. No credentials or recovery material are echoed.
constexpr size_t maxLine = 64 + 64 + 64 + 2 * kMaxDer + 32;
char line[maxLine];
size_t used = 0;
bool discard = false;
uint32_t lastByte = 0;

bool localCommand() {
  if (strcmp(line, "INFO") == 0) {
    Serial.print("GATE ");
    for (uint8_t b : authority.gate()) Serial.printf("%02x", b);
    Serial.printf(" %s\n", registry.state() ? "configured" : registry.canProvision() ? "blank" : "locked");
    return true;
  }
  if (strcmp(line, "CANCEL") == 0) {
    authority.setup.cancel();
    return true;
  }
  RequestId request{};
  esp_fill_random(request.data(), request.size());
  return stageSelection(line, registry, authority.setup, authority.gate(), request, millis());
}
}  // namespace

#ifdef D5_LEGACY_COMPAT
static_assert(sizeof(D5_LEGACY_PHRASE) > 1 &&
              sizeof(D5_LEGACY_PHRASE) <= LegacySession::maxPhrase + 1,
              "Configure a nonempty local legacy phrase");
LegacySession& legacySession() {
  static LegacySession session(D5_LEGACY_PHRASE,
      [](uint8_t* bytes, size_t n) { esp_fill_random(bytes, n); }, output);
  return session;
}
bool legacyAllowed() { return registry.legacyActive(output.legacyConfigured()); }
bool legacyReady() { return output.ready(); }
#endif

void initializeOutput() {
#ifdef D5_RADIO_BENCH
  radio::holdInactive();
#elif defined(D5_EXPANDED_PED)
  Serial.println("Newhaven expanded standard PED 2.1");
#endif
  output.begin();
}

void initialize(const mbedtls_x509_crt& cert) {
  authority.load(cert);
#ifdef D5_RADIO_BENCH
  radio::start();
#endif
}

void service(bool idle) {
#ifdef D5_ENABLE_PED_OUTPUT
  output.sample();
#endif
#ifdef D5_BENCH_CONTACT
  contact_test::report();
#endif
  authority.setup.pending(millis());
#ifdef D5_RADIO_BENCH
  // The trial owns USB. Do not allow local staging or recovery.
  (void)idle;
  return;
#endif
  if (used && (!idle || uint32_t(millis() - lastByte) > 3000)) {
    explicit_bzero(line, sizeof(line));
    used = 0;
    discard = true;
  }
  for (int budget = 256; budget && Serial.available(); --budget) {
    int c = Serial.read();
    lastByte = millis();
    if (!idle) discard = true;
    if (c == '\n') {
      line[used] = 0;
      bool accepted = !discard && localCommand();
      explicit_bzero(line, sizeof(line));
      used = 0;
      discard = false;
      Serial.println(accepted ? "LOCAL OK" : "LOCAL REFUSED");
    } else if (c != '\r') {
      if (c < 32 || c > 126 || used + 1 >= sizeof(line)) {
        explicit_bzero(line, sizeof(line));
        used = 0;
        discard = true;
      } else if (!discard) {
        line[used++] = char(c);
      }
    }
  }
}

bool prepareTrust(mbedtls_x509_crt& anchors) { return authority.trust(anchors, millis()); }
bool selectPeer(const mbedtls_x509_crt* peer) { return authority.select(peer); }
bool processRequest(const uint8_t* data, size_t size, uint8_t* response, size_t& length) {
#ifdef D5_RADIO_BENCH
  if (!radio::readOperation(data, size)) return false;
  radio::metrics("ble-read");
#endif
  if (!connected()) return false;
  bool handled = authority.process(data, size, response, length, millis());
  if (authority.setup.takeCommitted()) Serial.println("OWNER COMMITTED");
  return handled;
}
}  // namespace access_v2
