#include "nvs_store.h"

#ifdef ESP_PLATFORM
#include <esp_partition.h>
#include <nvs.h>
#include <nvs_flash.h>
#include <cstring>

namespace access_v2 {
namespace {
constexpr char partitionName[] = "gate_access";
constexpr char namespaceName[] = "access";
constexpr uint32_t start = 0x3e0000;
constexpr uint32_t end = 0x3f0000;

const char* name(Record record) {
  switch (record) {
    case Record::Primary: return "primary";
    case Record::Mirror: return "mirror";
    case Record::Seal: return "seal";
    case Record::PedPrimary: return "ped_primary";
    case Record::PedMirror: return "ped_mirror";
    case Record::PedSeal: return "ped_seal";
  }
  return nullptr;
}

const esp_partition_t* checkedPartition() {
  const esp_partition_t* found = nullptr;
  auto it = esp_partition_find(ESP_PARTITION_TYPE_ANY, ESP_PARTITION_SUBTYPE_ANY, nullptr);
  while (it) {
    const auto* part = esp_partition_get(it);
    const bool named = strcmp(part->label, partitionName) == 0;
    const bool overlaps = part->address < end && uint64_t(part->address) + part->size > start;
    if (named || overlaps) {
      if (found || !named || part->readonly || part->type != ESP_PARTITION_TYPE_DATA ||
          part->subtype != ESP_PARTITION_SUBTYPE_DATA_NVS ||
          part->address != start || part->size != end - start) {
        esp_partition_iterator_release(it);
        return nullptr;
      }
      found = part;
    }
    it = esp_partition_next(it);
  }
  return found;
}
}  // namespace

bool NvsStore::pristine() {
  if (initialized_) return false;
  const auto* part = checkedPartition();
  if (!part) return false;
  uint8_t block[256];
  for (size_t offset = 0; offset < part->size; offset += sizeof(block)) {
    if (esp_partition_read(part, offset, block, sizeof(block)) != ESP_OK) return false;
    for (uint8_t byte : block)
      if (byte != 0xff) return false;
  }
  return true;
}

bool NvsStore::initialize() {
  if (!initialized_) {
    initialized_ = checkedPartition() && nvs_flash_init_partition(partitionName) == ESP_OK;
  }
  // Never erase or repair failed initialization. Only an intentional local
  // service procedure can reconcile an interrupted or damaged store.
  return initialized_;
}

Read NvsStore::read(Record record, uint8_t* data, size_t capacity, size_t& size) {
  size = 0;
  const char* key = name(record);
  if (!key || !initialize()) return Read::Error;
  nvs_handle_t handle;
  esp_err_t result = nvs_open_from_partition(partitionName, namespaceName, NVS_READONLY, &handle);
  if (result == ESP_ERR_NVS_NOT_FOUND) return Read::Missing;
  if (result != ESP_OK) return Read::Error;
  size = capacity;
  result = nvs_get_blob(handle, key, data, &size);
  nvs_close(handle);
  if (result == ESP_ERR_NVS_NOT_FOUND) return Read::Missing;
  return result == ESP_OK && size <= capacity ? Read::Found : Read::Error;
}

bool NvsStore::write(Record record, const uint8_t* data, size_t size) {
  const char* key = name(record);
  if (!key || !initialize()) return false;
  nvs_handle_t handle;
  if (nvs_open_from_partition(partitionName, namespaceName, NVS_READWRITE, &handle) != ESP_OK)
    return false;
  const bool saved = nvs_set_blob(handle, key, data, size) == ESP_OK && nvs_commit(handle) == ESP_OK;
  nvs_close(handle);
  return saved;
}
}  // namespace access_v2
#endif
