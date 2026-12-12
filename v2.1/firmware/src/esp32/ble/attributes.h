#pragma once
#include <esp_gatts_api.h>

namespace transport {
esp_gatts_attr_db_t primaryService(uint8_t* uuid);
esp_gatts_attr_db_t characteristic(uint8_t* properties);
esp_gatts_attr_db_t subscription();
}
