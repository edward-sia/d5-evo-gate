#include "fake_nvs.h"

#include <cstring>

namespace fake_nvs {
State state;
}

using fake_nvs::state;

namespace {
const esp_err_t kNotFound = 0x105;  // ESP_ERR_NOT_FOUND
const nvs_handle_t kHandle = 1;
}  // namespace

esp_err_t nvs_flash_init_partition(const char* label) {
  if (state.partition != label) return kNotFound;
  if (state.initResult != ESP_OK) return state.initResult;
  state.initialized = true;
  return ESP_OK;
}

esp_err_t nvs_flash_deinit_partition(const char* label) {
  if (state.partition != label || !state.initialized) return ESP_FAIL;
  state.initialized = false;
  return ESP_OK;
}

esp_err_t nvs_flash_erase_partition(const char* label) {
  if (state.partition != label) return kNotFound;
  state.committed.clear();
  state.initResult = ESP_OK;
  ++state.erases;
  return ESP_OK;
}

esp_err_t nvs_open_from_partition(const char* part, const char* name, nvs_open_mode_t mode,
                                  nvs_handle_t* handle) {
  if (state.partition != part || !state.initialized || state.openHandles) return ESP_FAIL;
  if (mode == NVS_READONLY && !state.committed.count(name)) return ESP_ERR_NVS_NOT_FOUND;
  state.openNamespace = name;
  state.openMode = mode;
  state.pending = state.committed[name];
  ++state.openHandles;
  *handle = kHandle;
  return ESP_OK;
}

esp_err_t nvs_set_blob(nvs_handle_t handle, const char* key, const void* value, size_t length) {
  if (handle != kHandle || state.openMode != NVS_READWRITE) return ESP_FAIL;
  const uint8_t* bytes = static_cast<const uint8_t*>(value);
  state.pending[key].assign(bytes, bytes + length);
  return ESP_OK;
}

esp_err_t nvs_get_blob(nvs_handle_t handle, const char* key, void* out, size_t* length) {
  if (handle != kHandle) return ESP_FAIL;
  const fake_nvs::Blobs& blobs = state.committed[state.openNamespace];
  const auto found = blobs.find(key);
  if (found == blobs.end()) return ESP_ERR_NVS_NOT_FOUND;
  if (*length < found->second.size()) return ESP_ERR_NVS_INVALID_LENGTH;
  memcpy(out, found->second.data(), found->second.size());
  *length = found->second.size();
  return ESP_OK;
}

esp_err_t nvs_commit(nvs_handle_t handle) {
  if (handle != kHandle || state.failCommit) return ESP_FAIL;
  state.committed[state.openNamespace] = state.pending;
  return ESP_OK;
}

void nvs_close(nvs_handle_t handle) {
  if (handle != kHandle) return;
  state.pending.clear();
  --state.openHandles;
}
