#include "attributes.h"

namespace transport {
esp_gatts_attr_db_t primaryService(uint8_t* uuid) {
  static uint16_t primary = ESP_GATT_UUID_PRI_SERVICE;
  return {{ESP_GATT_AUTO_RSP}, {2, reinterpret_cast<uint8_t*>(&primary), ESP_GATT_PERM_READ, 16, 16, uuid}};
}

esp_gatts_attr_db_t characteristic(uint8_t* properties) {
  static uint16_t declaration = ESP_GATT_UUID_CHAR_DECLARE;
  return {{ESP_GATT_AUTO_RSP}, {2, reinterpret_cast<uint8_t*>(&declaration), ESP_GATT_PERM_READ, 1, 1, properties}};
}

esp_gatts_attr_db_t subscription() {
  static uint16_t ccc = ESP_GATT_UUID_CHAR_CLIENT_CONFIG;
  static uint8_t disabled[2]{};
  return {{ESP_GATT_RSP_BY_APP}, {2, reinterpret_cast<uint8_t*>(&ccc),
          ESP_GATT_PERM_READ | ESP_GATT_PERM_WRITE, 2, 2, disabled}};
}
}
