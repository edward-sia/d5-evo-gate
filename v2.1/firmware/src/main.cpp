#include <Arduino.h>
#include <esp_random.h>
#include <nvs_store.h>
#include "app_config.h"
#include "session.h"
#ifdef D5_LEGACY_COMPAT
#include "legacy.h"
#endif
#include "esp32/gatt.h"
#include "esp32/pedestrian.h"
#include "esp32/usb_setup.h"

namespace access_v2 {
bool connected() {
  portENTER_CRITICAL(&transport::lock);
  const bool live = transport::peerLink.state == Link::Connected && !transport::peerLink.invalid;
  portEXIT_CRITICAL(&transport::lock);
  return live;
}

namespace {
NvsStore storage;
Registry registry(storage);
Pedestrian output;
Authority authority(registry, output);
}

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
#ifdef D5_EXPANDED_PED
  Serial.println("Newhaven expanded standard PED 2.1");
#endif
  output.begin();
}

void initialize(const mbedtls_x509_crt& cert) {
  authority.load(cert);
}

void service(bool idle) {
#ifdef D5_ENABLE_PED_OUTPUT
  output.sample();
#endif
  authority.setup.pending(millis());
  usb::service(idle, registry, authority);
}

bool prepareTrust(mbedtls_x509_crt& anchors) { return authority.trust(anchors, millis()); }
bool selectPeer(const mbedtls_x509_crt* peer) { return authority.select(peer); }
bool processRequest(const uint8_t* data, size_t size, uint8_t* response, size_t& length) {
  if (!connected()) return false;
  bool handled = authority.process(data, size, response, length, millis());
  if (authority.setup.takeCommitted()) Serial.println("OWNER COMMITTED");
  return handled;
}
}

using namespace transport;

void setup() {
  Serial.begin(115200);
  access_v2::initializeOutput();
  configureTLS();
  access_v2::initialize(certificate);
  setupBluetooth();
  Serial.println("D5 device access ready");
}

void loop() {
  serviceConnection();
}
