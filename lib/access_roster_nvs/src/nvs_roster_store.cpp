#include "nvs_roster_store.h"

#include <nvs.h>
#include <nvs_flash.h>

namespace gate_access {
namespace {

const char kNamespace[] = "access";
const char kKey[] = "roster";

}  // namespace

bool NvsRosterStore::open() {
  if (!opened_) opened_ = nvs_flash_init_partition(partition_) == ESP_OK;
  return opened_;
}

StoreRead NvsRosterStore::read(uint8_t* bytes, size_t capacity, size_t& size) {
  size = 0;
  if (!open()) return StoreRead::Error;

  nvs_handle_t handle;
  esp_err_t result = nvs_open_from_partition(partition_, kNamespace, NVS_READONLY, &handle);
  if (result == ESP_ERR_NVS_NOT_FOUND) return StoreRead::Missing;  // Namespace never written.
  if (result != ESP_OK) return StoreRead::Error;

  size_t length = capacity;
  result = nvs_get_blob(handle, kKey, bytes, &length);
  nvs_close(handle);
  if (result == ESP_ERR_NVS_NOT_FOUND) return StoreRead::Missing;
  if (result != ESP_OK) return StoreRead::Error;
  size = length;
  return StoreRead::Found;
}

bool NvsRosterStore::write(const uint8_t* bytes, size_t size) {
  if (!open()) return false;

  nvs_handle_t handle;
  if (nvs_open_from_partition(partition_, kNamespace, NVS_READWRITE, &handle) != ESP_OK) return false;
  const bool saved = nvs_set_blob(handle, kKey, bytes, size) == ESP_OK && nvs_commit(handle) == ESP_OK;
  nvs_close(handle);
  return saved;
}

bool NvsRosterStore::erase() {
  if (opened_) {
    nvs_flash_deinit_partition(partition_);
    opened_ = false;
  }
  return nvs_flash_erase_partition(partition_) == ESP_OK && open();
}

}  // namespace gate_access
