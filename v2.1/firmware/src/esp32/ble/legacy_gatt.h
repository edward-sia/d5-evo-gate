#pragma once
#ifdef D5_LEGACY_COMPAT
#include <esp_gatts_api.h>

namespace transport {
namespace legacy {
enum class Kind { Read, Write, Prepare, Execute, Cancel };
void create(esp_gatt_if_t id);
void start(const esp_ble_gatts_cb_param_t& event);
bool started(uint16_t handle);
void configureScanResponse(bool enabled);
bool owns(uint16_t handle);
bool modern(uint16_t peer);
void submit(Kind kind, uint16_t peer, uint32_t trans, uint16_t handle = 0,
            uint16_t offset = 0, uint16_t size = 0, const uint8_t* data = nullptr);
bool service();
void reset();
}
}
#endif
