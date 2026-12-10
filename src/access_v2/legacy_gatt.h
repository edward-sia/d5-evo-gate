#pragma once
// Included inside namespace bench by the optional dual-service GATT adapter.
// Callbacks copy one ATT transaction. Only the controller loop evaluates
// credentials, consults the registry, sends legacy replies or requests PED.
namespace old {
enum Attribute { Service, CommandDecl, Command, StatusDecl, Status, StatusCCC,
                 ChallengeDecl, Challenge, InfoDecl, Info, AuthDecl, Auth, AuthCCC, Count };
uint16_t handles[Count]{};
uint8_t uuids[6][16] = {{0xc1,0x0c,0x2c,0x9d,0xf7,0x95,0x43,0x8a,0x00,0x4f,0x66,0x3f,0xc4,0x2e,0x8c,0x4b}};
uint8_t readOnly = ESP_GATT_CHAR_PROP_BIT_READ;
uint8_t notify = ESP_GATT_CHAR_PROP_BIT_READ | ESP_GATT_CHAR_PROP_BIT_NOTIFY;
esp_gatts_attr_db_t attributes[Count]{};

void create() {
  for (unsigned i=1; i<6; ++i) {
    memcpy(uuids[i], uuids[0], 16);
    uuids[i][0] += i;
  }
  attributes[Service] = {{ESP_GATT_AUTO_RSP}, {2, reinterpret_cast<uint8_t*>(&primary),
      ESP_GATT_PERM_READ, 16, 16, uuids[0]}};
  const Attribute values[] = {Command, Status, Challenge, Info, Auth};
  for (unsigned i=0; i<5; ++i) {
    const auto value = values[i];
    auto* property = value == Command ? &writeProperty :
                     (value == Status || value == Auth) ? &notify : &readOnly;
    attributes[value-1] = {{ESP_GATT_AUTO_RSP}, {2, reinterpret_cast<uint8_t*>(&declaration),
        ESP_GATT_PERM_READ, 1, 1, property}};
    const uint16_t permission = value == Command ? ESP_GATT_PERM_WRITE : ESP_GATT_PERM_READ;
    attributes[value] = {{ESP_GATT_RSP_BY_APP}, {16, uuids[i+1], permission, 80, 0, nullptr}};
  }
  for (auto index : {StatusCCC, AuthCCC})
    attributes[index] = {{ESP_GATT_RSP_BY_APP}, {2, reinterpret_cast<uint8_t*>(&ccc),
        ESP_GATT_PERM_READ | ESP_GATT_PERM_WRITE, 2, 2, disabled}};
  ESP_ERROR_CHECK(esp_ble_gatts_create_attr_tab(attributes, interfaceId, Count, 1));
}

// Two 128-bit identifiers exceed one legacy advertising packet. The modern
// UUID stays in the advertisement. Active scanners get v1 in the scan response
// only while the saved setting and local firmware configuration both permit it.
void configureAdvertisement() {
  uint8_t bytes[21] = {2, 1, 6, 17, 6};
  memcpy(bytes+5, serviceUUID, 16);
  ESP_ERROR_CHECK(esp_ble_gap_config_adv_data_raw(bytes, sizeof(bytes)));
}

bool initialLegacy = false;
void configureScanResponse(bool enabled) {
  uint8_t bytes[27] = {8, 9, 'D','5','-','G','a','t','e',17,6};
  memcpy(bytes+11, uuids[0], 16);
  ESP_ERROR_CHECK(esp_ble_gap_config_scan_rsp_data_raw(bytes, enabled ? 27 : 9));
}

enum class Route { Unselected, Modern, Legacy };
enum class Kind { Read, Write, Prepare, Execute, Cancel };
struct Event {
  Kind kind;
  uint16_t peer, handle, offset, size;
  uint32_t transaction;
  uint8_t bytes[access_v2::LegacySession::maxCommand];
};
Route route = Route::Unselected;
Event queued{};
bool pending = false;

// Called with the shared transport lock held. A connection never changes
// protocol, including after an authentication error.
bool select(uint16_t peer, Route requested) {
  if (linkState != Link::Connected || peer != connectionId || invalid) return false;
  if (route == Route::Unselected) route = requested;
  return route == requested;
}

bool modern(uint16_t peer) {
  portENTER_CRITICAL(&lock);
  bool ok = select(peer, Route::Modern);
  if (!ok && peer == connectionId) invalid = true;
  portEXIT_CRITICAL(&lock);
  return ok;
}

bool owns(uint16_t handle) {
  return handles[Service] && handle >= handles[Service] && handle <= handles[AuthCCC];
}

void submit(Kind kind, uint16_t peer, uint32_t trans, uint16_t handle = 0,
            uint16_t offset = 0, uint16_t size = 0, const uint8_t* data = nullptr) {
  portENTER_CRITICAL(&lock);
  bool ok = select(peer, Route::Legacy) && !pending && size <= sizeof(queued.bytes) && (!size || data);
  if (ok) {
    queued = {kind, peer, handle, offset, size, trans, {}};
    if (size) memcpy(queued.bytes, data, size);
    pending = true;
  } else if (peer == connectionId) invalid = true;
  portEXIT_CRITICAL(&lock);
  if (!ok) disconnectPeer(peer);
}

bool opened = false, notifyStatus = false, notifyAuth = false, pulsing = false;
uint32_t connectedAt = 0, pulseAt = 0;
const char* previousAuth = "";
const char* previousStatus = "";

void clear() {
  access_v2::legacySession().close();
  opened = notifyStatus = notifyAuth = pulsing = false;
  previousAuth = previousStatus = "";
  portENTER_CRITICAL(&lock);
  route = Route::Unselected;
  pending = false;
  explicit_bzero(&queued, sizeof(queued));
  portEXIT_CRITICAL(&lock);
}

const char* status(uint32_t now) {
  if (pulsing && uint32_t(now-pulseAt) >= 500) pulsing = false;
  if (pulsing) return "pulsing";
  return access_v2::legacyReady() ? "ready" : "cooldown";
}

void changed(uint16_t peer, Attribute key, bool subscribed, const char* value, const char*& prior) {
  if (!strcmp(value, prior)) return;
  prior = value;
  if (subscribed)
    esp_ble_gatts_send_indicate(interfaceId, peer, handles[key], strlen(value),
                                reinterpret_cast<uint8_t*>(const_cast<char*>(value)), false);
}

bool respond(const Event& e, uint32_t now, size_t readLimit) {
  auto& session = access_v2::legacySession();
  esp_gatt_rsp_t reply{};
  auto& value = reply.attr_value;
  value.handle = e.handle;
  value.offset = e.offset;
  bool ok = false;
  bool withValue = false;
  if (e.kind == Kind::Read) {
    const char* text = nullptr;
    if (e.handle == handles[Status]) text = status(now);
    if (e.handle == handles[Auth]) text = session.auth(now);
    if (e.handle == handles[Challenge]) text = session.challenge();
    if (e.handle == handles[Info]) text = "Read challenge, write AUTHRESP <hex>, then PED";
    if (text && e.offset <= strlen(text)) {
      value.len = std::min(readLimit, strlen(text)-e.offset);
      memcpy(value.value, text+e.offset, value.len);
      ok = true;
    } else if (!e.offset && (e.handle == handles[StatusCCC] || e.handle == handles[AuthCCC])) {
      value.len = 2;
      value.value[0] = e.handle == handles[StatusCCC] ? notifyStatus : notifyAuth;
      ok = true;
    }
    withValue = true;
  } else if (e.kind == Kind::Cancel) {
    session.cancelPrepared();
    ok = true;
  } else if (e.kind == Kind::Execute) {
    ok = session.execute(now, access_v2::legacyAllowed());
  } else if (e.kind == Kind::Prepare && e.handle == handles[Command]) {
    ok = session.prepare(e.offset, e.bytes, e.size);
    if (ok) {
      value.len = e.size;
      memcpy(value.value, e.bytes, e.size);
      withValue = true;
    }
  } else if (e.kind == Kind::Write && !e.offset && !session.preparing()) {
    if (e.handle == handles[Command]) {
      ok = session.command(e.bytes, e.size, now, access_v2::legacyAllowed());
      if (ok && (e.size == 3 || e.size == 7)) {
        pulsing = true;
        pulseAt = now;
      }
    } else if (e.size == 2 && e.bytes[0] <= 1 && e.bytes[1] == 0) {
      if (e.handle == handles[StatusCCC]) { notifyStatus = e.bytes[0]; ok = true; }
      if (e.handle == handles[AuthCCC]) { notifyAuth = e.bytes[0]; ok = true; }
    }
  }
  // Never acknowledge a rejected command as successful. End a malformed
  // transaction so no prepared bytes can be committed on a later attempt.
  bool sent = esp_ble_gatts_send_response(interfaceId, e.peer, e.transaction,
      ok ? ESP_GATT_OK : ESP_GATT_ERROR, ok && withValue ? &reply : nullptr) == ESP_OK;
  explicit_bzero(&reply, sizeof(reply));
  return ok && sent;
}
}  // namespace old

// Called only by loop(). Waiting for protocol selection counts against the
// same bounded lease. A legacy peer never starts a modern TLS exchange.
bool serviceLegacy() {
  using namespace old;
  Event event{};
  portENTER_CRITICAL(&lock);
  const auto selected = route;
  const bool live = linkState == Link::Connected && !invalid;
  const uint16_t peer = connectionId;
  const bool have = pending;
  const size_t readLimit = peerLimit + 2;
  if (have) {
    event = queued;
    explicit_bzero(&queued, sizeof(queued));
    pending = false;
  }
  portEXIT_CRITICAL(&lock);
  if (selected == Route::Modern) return false;
  const uint32_t now = millis();
  if (!opened) {
    connectedAt = now;
    opened = true;
  }
  bool ok = live && uint32_t(now-connectedAt) < maxSessionMs;
  if (selected == Route::Legacy) {
    ok = ok && access_v2::legacyAllowed();
    if (ok && have) {
      auto& session = access_v2::legacySession();
      if (!session.challenge()[0]) session.open(now);
      ok = respond(event, now, readLimit);
    }
    if (ok) {
      changed(peer, Auth, notifyAuth, access_v2::legacySession().auth(now), previousAuth);
      changed(peer, Status, notifyStatus, status(now), previousStatus);
    }
  }
  explicit_bzero(&event, sizeof(event));
  if (!ok) {
    portENTER_CRITICAL(&lock);
    const bool closing = linkState == Link::Connected && peer == connectionId;
    if (closing) linkState = Link::Closing;
    portEXIT_CRITICAL(&lock);
    if (closing) disconnectPeer(peer);
  }
  return true;
}

