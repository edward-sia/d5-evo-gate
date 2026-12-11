#include "infrastructure/nvs_roster_repository.h"

#include <nvs.h>
#include <nvs_flash.h>

namespace gate_access {
namespace {

const char kPartition[] = "gate_access";
const char kNamespace[] = "access";
const char kKey[] = "roster";

}  // namespace

bool NvsRosterRepository::open() {
  if (!opened_) opened_ = nvs_flash_init_partition(kPartition) == ESP_OK;
  return opened_;
}

LoadResult NvsRosterRepository::load(Roster& out) {
  out = Roster();
  if (!open()) return LoadResult::Failed;

  nvs_handle_t handle;
  esp_err_t result = nvs_open_from_partition(kPartition, kNamespace, NVS_READONLY, &handle);
  if (result == ESP_ERR_NVS_NOT_FOUND) return LoadResult::Missing;
  if (result != ESP_OK) return LoadResult::Failed;

  size_t size = sizeof(buffer_);
  result = nvs_get_blob(handle, kKey, buffer_, &size);
  nvs_close(handle);
  if (result == ESP_ERR_NVS_NOT_FOUND) return LoadResult::Missing;
  if (result != ESP_OK || !decodeRoster(buffer_, size, out)) return LoadResult::Failed;
  return LoadResult::Found;
}

bool NvsRosterRepository::save(const Roster& roster) {
  const size_t size = encodeRoster(roster, buffer_, sizeof(buffer_));
  if (size == 0 || !open()) return false;

  nvs_handle_t handle;
  if (nvs_open_from_partition(kPartition, kNamespace, NVS_READWRITE, &handle) != ESP_OK) return false;
  const bool saved = nvs_set_blob(handle, kKey, buffer_, size) == ESP_OK && nvs_commit(handle) == ESP_OK;
  nvs_close(handle);
  return saved;
}

bool NvsRosterRepository::erase() {
  if (opened_) {
    nvs_flash_deinit_partition(kPartition);
    opened_ = false;
  }
  return nvs_flash_erase_partition(kPartition) == ESP_OK && open();
}

}  // namespace gate_access
