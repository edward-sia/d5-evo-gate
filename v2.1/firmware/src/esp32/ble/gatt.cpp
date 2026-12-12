#include <Arduino.h>
#include <esp32-hal-bt.h>
#include <esp_gap_ble_api.h>
#include <esp_gatts_api.h>
#include <esp_gatt_common_api.h>

#include "app_config.h"
#include "attributes.h"
#include "esp32/controller.h"
#include "gatt.h"
#include "legacy_gatt.h"
#include "runtime.h"
#include "transport/diagnostics.h"

extern "C" bool bleInUse() { return true; }

namespace transport {
namespace {
enum Handle { Service, InputDeclaration, Input, OutputDeclaration, Output, Subscription, Count };
uint16_t handles[Count]{};
esp_gatt_if_t interfaceId = ESP_GATT_IF_NONE;
bool subscribed = false;

uint8_t writeProperty = ESP_GATT_CHAR_PROP_BIT_WRITE;
uint8_t indicateProperty = ESP_GATT_CHAR_PROP_BIT_INDICATE;
uint8_t serviceUUID[] = {0x20,0x12,0xa3,0x82,0x98,0x57,0xbd,0x90,0x54,0x45,0xb9,0xb1,0x60,0x18,0x02,0x92};
uint8_t inputUUID[16], outputUUID[16];

esp_gatts_attr_db_t attributes[Count] = {
  primaryService(serviceUUID),
  characteristic(&writeProperty),
  {{ESP_GATT_RSP_BY_APP}, {16, inputUUID, ESP_GATT_PERM_WRITE, maxFrameBytes, 0, nullptr}},
  characteristic(&indicateProperty),
  {{ESP_GATT_RSP_BY_APP}, {16, outputUUID, 0, maxFrameBytes, 0, nullptr}},
  subscription()
};

#ifdef D5_LEGACY_COMPAT
bool initialLegacy = false;
void configureAdvertisement() {
  uint8_t bytes[21] = {2, 1, 6, 17, 6};
  memcpy(bytes + 5, serviceUUID, 16);
  ESP_ERROR_CHECK(esp_ble_gap_config_adv_data_raw(bytes, sizeof(bytes)));
}
#endif

esp_ble_adv_params_t advertising{};
}

void advertise() {
#ifdef D5_LEGACY_COMPAT
  legacy::configureScanResponse(access_v2::legacyAllowed());
#else
  ESP_ERROR_CHECK(esp_ble_gap_start_advertising(&advertising));
#endif
}

namespace {
void gapEvent(esp_gap_ble_cb_event_t event, esp_ble_gap_cb_param_t* param) {
#ifdef D5_LEGACY_COMPAT
  if (event == ESP_GAP_BLE_ADV_DATA_RAW_SET_COMPLETE_EVT) {
    requireSuccess(param->adv_data_raw_cmpl.status == ESP_BT_STATUS_SUCCESS ? 0 : -1);
    legacy::configureScanResponse(initialLegacy);
  } else if (event == ESP_GAP_BLE_SCAN_RSP_DATA_RAW_SET_COMPLETE_EVT) {
    requireSuccess(param->scan_rsp_data_raw_cmpl.status == ESP_BT_STATUS_SUCCESS ? 0 : -1);
    ESP_ERROR_CHECK(esp_ble_gap_start_advertising(&advertising));
  }
#else
  if (event == ESP_GAP_BLE_ADV_DATA_SET_COMPLETE_EVT) {
    ESP_ERROR_CHECK(param->adv_data_cmpl.status == ESP_BT_STATUS_SUCCESS ? ESP_OK : ESP_FAIL);
    advertise();
  }
#endif
}

void readAttribute(esp_gatt_if_t id, const esp_ble_gatts_cb_param_t& event) {
  const auto& read = event.read;
#ifdef D5_LEGACY_COMPAT
  if (legacy::owns(read.handle)) {
    legacy::submit(legacy::Kind::Read, read.conn_id, read.trans_id, read.handle, read.offset);
    return;
  }
  if (!legacy::modern(read.conn_id)) {
    disconnectPeer(read.conn_id);
    return;
  }
#endif
  esp_gatt_rsp_t reply{};
  reply.attr_value.handle = read.handle;
  reply.attr_value.len = 2;
  reply.attr_value.value[0] = subscribed ? 2 : 0;
  const bool ok = read.handle == handles[Subscription] && !read.offset;
  esp_ble_gatts_send_response(id, read.conn_id, read.trans_id,
                              ok ? ESP_GATT_OK : ESP_GATT_READ_NOT_PERMIT, ok ? &reply : nullptr);
}

void writeAttribute(esp_gatt_if_t id, const esp_ble_gatts_cb_param_t& event) {
  const auto& w = event.write;
#ifdef D5_LEGACY_COMPAT
  if (legacy::owns(w.handle)) {
    if (!w.need_rsp) {
      disconnectPeer(w.conn_id);
      return;
    }
    legacy::submit(w.is_prep ? legacy::Kind::Prepare : legacy::Kind::Write, w.conn_id, w.trans_id,
                   w.handle, w.offset, w.len, w.value);
    return;
  }
  if (!legacy::modern(w.conn_id)) {
    disconnectPeer(w.conn_id);
    return;
  }
#endif
  bool valid = false;
  if (w.need_rsp && !w.is_prep && !w.offset && w.conn_id == LockedPeer()->connectionId) {
    if (w.handle == handles[Subscription] && w.len == 2 && w.value[1] == 0 &&
        (w.value[0] == 0 || w.value[0] == 2)) {
      subscribed = w.value[0] == 2;
      valid = true;
    } else if (w.handle == handles[Input] && subscribed) {
      valid = LockedPeer()->receiveFrame(w.conn_id, w.value, w.len);
    }
  }
  if (!valid) disconnectPeer(w.conn_id);
  if (w.need_rsp) esp_ble_gatts_send_response(id, w.conn_id, w.trans_id,
                                             valid ? ESP_GATT_OK : ESP_GATT_INVALID_PDU, nullptr);
}

void gattEvent(esp_gatts_cb_event_t event, esp_gatt_if_t id, esp_ble_gatts_cb_param_t* param) {
  switch (event) {
    case ESP_GATTS_REG_EVT:
      ESP_ERROR_CHECK(param->reg.status == ESP_GATT_OK ? ESP_OK : ESP_FAIL);
      interfaceId = id;
      ESP_ERROR_CHECK(esp_ble_gatts_create_attr_tab(attributes, id, Count, 0));
      break;
    case ESP_GATTS_CREAT_ATTR_TAB_EVT:
#ifdef D5_LEGACY_COMPAT
      if (param->add_attr_tab.svc_inst_id == 1) {
        legacy::start(*param);
        break;
      }
#endif
      ESP_ERROR_CHECK(param->add_attr_tab.status == ESP_GATT_OK &&
                      param->add_attr_tab.num_handle == Count ? ESP_OK : ESP_FAIL);
      memcpy(handles, param->add_attr_tab.handles, sizeof(handles));
      ESP_ERROR_CHECK(esp_ble_gatts_start_service(handles[Service]));
      break;
    case ESP_GATTS_START_EVT: {
      ESP_ERROR_CHECK(param->start.status == ESP_GATT_OK ? ESP_OK : ESP_FAIL);
#ifdef D5_LEGACY_COMPAT
      if (param->start.service_handle == handles[Service]) legacy::create(interfaceId);
      else if (legacy::started(param->start.service_handle)) configureAdvertisement();
#else
      esp_ble_adv_data_t data{};
      data.flag = ESP_BLE_ADV_FLAG_GEN_DISC | ESP_BLE_ADV_FLAG_BREDR_NOT_SPT;
      data.include_name = true;
      data.service_uuid_len = sizeof(serviceUUID);
      data.p_service_uuid = serviceUUID;
      ESP_ERROR_CHECK(esp_ble_gap_config_adv_data(&data));
#endif
      break;
    }
    case ESP_GATTS_CONNECT_EVT: {
      auto& peer = param->connect;
      if (!LockedPeer()->acceptPeer(peer.conn_id)) {
        esp_ble_gatts_close(id, peer.conn_id);
        break;
      }
      subscribed = false;
      esp_ble_conn_update_params_t update{};
      memcpy(update.bda, peer.remote_bda, sizeof(update.bda));
      update.min_int = update.max_int = 12;
      update.timeout = 400;
      esp_ble_gap_update_conn_params(&update);
      break;
    }
    case ESP_GATTS_MTU_EVT:
      LockedPeer()->updateMTU(param->mtu.conn_id, param->mtu.mtu);
      break;
    case ESP_GATTS_READ_EVT:
      readAttribute(id, *param);
      break;
    case ESP_GATTS_WRITE_EVT:
      writeAttribute(id, *param);
      break;
#ifdef D5_LEGACY_COMPAT
    case ESP_GATTS_EXEC_WRITE_EVT: {
      const auto& w = param->exec_write;
      legacy::submit(w.exec_write_flag == ESP_GATT_PREP_WRITE_EXEC ? legacy::Kind::Execute : legacy::Kind::Cancel,
                  w.conn_id, w.trans_id);
      break;
    }
#endif
    case ESP_GATTS_CONF_EVT:
      if (param->conf.handle == handles[Output])
        LockedPeer()->completeIndication(param->conf.conn_id, param->conf.status == ESP_GATT_OK);
      break;
    case ESP_GATTS_DISCONNECT_EVT:
      LockedPeer()->releasePeer(param->disconnect.conn_id);
      break;
    default: break;
  }
}
}

void setupBluetooth() {
#ifdef D5_LEGACY_COMPAT
  initialLegacy = access_v2::legacyAllowed();
#endif
  memcpy(inputUUID, serviceUUID, 16);
  memcpy(outputUUID, serviceUUID, 16);
  inputUUID[12] = 0x61;
  outputUUID[12] = 0x62;
  advertising.adv_int_min = advertising.adv_int_max = 32;
  advertising.adv_type = ADV_TYPE_IND;
  advertising.own_addr_type = BLE_ADDR_TYPE_PUBLIC;
  advertising.channel_map = ADV_CHNL_ALL;
  advertising.adv_filter_policy = ADV_FILTER_ALLOW_SCAN_ANY_CON_ANY;
  requireSuccess(btBluedroidHostAcquire() ? 0 : -1);
  ESP_ERROR_CHECK(esp_ble_gap_set_device_name("D5-Gate"));
  ESP_ERROR_CHECK(esp_ble_gatt_set_local_mtu(maxFrameBytes + 3));
  ESP_ERROR_CHECK(esp_ble_gap_register_callback(gapEvent));
  ESP_ERROR_CHECK(esp_ble_gatts_register_callback(gattEvent));
  ESP_ERROR_CHECK(esp_ble_gatts_app_register(0));
}

bool indicateFrame(uint16_t id, uint8_t* bytes, size_t size) {
  return esp_ble_gatts_send_indicate(interfaceId, id, handles[Output], size, bytes, true) == ESP_OK;
}

void disconnectPeer(uint16_t id) { esp_ble_gatts_close(interfaceId, id); }
}
