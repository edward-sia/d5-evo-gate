#include <Arduino.h>
#include "app_config.h"
#ifdef D5_LEGACY_COMPAT
#include <esp_gap_ble_api.h>
#include "attributes.h"
#include "esp32/controller.h"
#include "gatt.h"
#include "legacy/legacy.h"
#include "legacy_gatt.h"
#include "runtime.h"
#include "transport/diagnostics.h"

namespace transport {
namespace legacy {
namespace {
esp_gatt_if_t interfaceId = ESP_GATT_IF_NONE;
uint8_t writeProperty = ESP_GATT_CHAR_PROP_BIT_WRITE;
enum Attribute { Service, CommandDecl, Command, StatusDecl, Status, StatusCCC,
                 ChallengeDecl, Challenge, InfoDecl, Info, AuthDecl, Auth, AuthCCC, Count };
uint16_t handles[Count]{};
uint8_t uuids[6][16] = {{0xc1,0x0c,0x2c,0x9d,0xf7,0x95,0x43,0x8a,0x00,0x4f,0x66,0x3f,0xc4,0x2e,0x8c,0x4b}};
uint8_t readOnly = ESP_GATT_CHAR_PROP_BIT_READ;
uint8_t notify = ESP_GATT_CHAR_PROP_BIT_READ | ESP_GATT_CHAR_PROP_BIT_NOTIFY;
esp_gatts_attr_db_t attributes[Count]{};
}

void create(esp_gatt_if_t id) {
  interfaceId = id;
  for (unsigned i = 1; i < 6; ++i) {
    memcpy(uuids[i], uuids[0], 16);
    uuids[i][0] += i;
  }
  attributes[Service] = primaryService(uuids[0]);
  const Attribute values[] = {Command, Status, Challenge, Info, Auth};
  for (unsigned i = 0; i < 5; ++i) {
    const auto value = values[i];
    auto* property = value == Command ? &writeProperty :
                     (value == Status || value == Auth) ? &notify : &readOnly;
    attributes[value - 1] = characteristic(property);
    const uint16_t permission = value == Command ? ESP_GATT_PERM_WRITE : ESP_GATT_PERM_READ;
    attributes[value] = {{ESP_GATT_RSP_BY_APP}, {16, uuids[i + 1], permission, 80, 0, nullptr}};
  }
  for (auto index : {StatusCCC, AuthCCC})
    attributes[index] = subscription();
  ESP_ERROR_CHECK(esp_ble_gatts_create_attr_tab(attributes, interfaceId, Count, 1));
}

void start(const esp_ble_gatts_cb_param_t& event) {
  const auto& table = event.add_attr_tab;
  requireSuccess(table.status == ESP_GATT_OK && table.num_handle == Count ? 0 : -1);
  memcpy(handles, table.handles, sizeof(handles));
  ESP_ERROR_CHECK(esp_ble_gatts_start_service(handles[Service]));
}

bool started(uint16_t handle) { return handle == handles[Service]; }

void configureScanResponse(bool enabled) {
  uint8_t bytes[27] = {8, 9, 'D','5','-','G','a','t','e',17,6};
  memcpy(bytes + 11, uuids[0], 16);
  ESP_ERROR_CHECK(esp_ble_gap_config_scan_rsp_data_raw(bytes, enabled ? 27 : 9));
}

namespace {
enum class Route { Unselected, Modern, Legacy };
struct Event {
  Kind kind;
  uint16_t peer, handle, offset, size;
  uint32_t transaction;
  uint8_t bytes[access_v2::LegacySession::maxCommand];
};
Route route = Route::Unselected;
Event queued{};
bool pending = false;

bool select(const LockedPeer& link, uint16_t peer, Route requested) {
  if (!link->connected() || peer != link->connectionId) return false;
  if (route == Route::Unselected) route = requested;
  return route == requested;
}
}

bool modern(uint16_t peer) {
  LockedPeer link;
  const bool ok = select(link, peer, Route::Modern);
  if (!ok && peer == link->connectionId) link->invalid = true;
  return ok;
}

bool owns(uint16_t handle) {
  return handles[Service] && handle >= handles[Service] && handle <= handles[AuthCCC];
}

void submit(Kind kind, uint16_t peer, uint32_t trans, uint16_t handle,
            uint16_t offset, uint16_t size, const uint8_t* data) {
  {
    LockedPeer link;
    if (select(link, peer, Route::Legacy) && !pending && size <= sizeof(queued.bytes) && (!size || data)) {
      queued = {kind, peer, handle, offset, size, trans, {}};
      if (size) memcpy(queued.bytes, data, size);
      pending = true;
      return;
    }
    if (peer == link->connectionId) link->invalid = true;
  }
  disconnectPeer(peer);
}

namespace {
bool opened = false, notifyStatus = false, notifyAuth = false, pulsing = false;
uint32_t connectedAt = 0, pulseAt = 0;
const char* previousAuth = "";
const char* previousStatus = "";
}

void reset() {
  access_v2::legacySession().close();
  opened = notifyStatus = notifyAuth = pulsing = false;
  previousAuth = previousStatus = "";
  LockedPeer link;
  route = Route::Unselected;
  pending = false;
  explicit_bzero(&queued, sizeof(queued));
}

namespace {
const char* status(uint32_t now) {
  if (pulsing && uint32_t(now - pulseAt) >= 500) pulsing = false;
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
      value.len = std::min(readLimit, strlen(text) - e.offset);
      memcpy(value.value, text + e.offset, value.len);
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
  bool sent = esp_ble_gatts_send_response(interfaceId, e.peer, e.transaction,
      ok ? ESP_GATT_OK : ESP_GATT_ERROR, ok && withValue ? &reply : nullptr) == ESP_OK;
  explicit_bzero(&reply, sizeof(reply));
  return ok && sent;
}
}

bool service() {
  Event event{};
  Route selected;
  uint16_t peer;
  bool have, live;
  size_t readLimit;
  {
    LockedPeer link;
    selected = route;
    live = link->connected();
    peer = link->connectionId;
    have = pending;
    readLimit = link->peerLimit + 2;
    if (have) {
      event = queued;
      explicit_bzero(&queued, sizeof(queued));
      pending = false;
    }
  }
  if (selected == Route::Modern) return false;
  const uint32_t now = millis();
  if (!opened) {
    connectedAt = now;
    opened = true;
  }
  bool ok = live && uint32_t(now - connectedAt) < maxSessionMs;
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
    {
      LockedPeer link;
      if (peer != link->connectionId || !link->beginClosing()) return true;
    }
    disconnectPeer(peer);
  }
  return true;
}
}
}
#endif
