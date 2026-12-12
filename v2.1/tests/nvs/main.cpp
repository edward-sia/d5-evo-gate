#include <nvs_store.h>
#include <nvs_flash.h>
#include <cassert>
#include <cstring>
#include <map>
#include <string>
#include <vector>

using namespace access_v2;

namespace {
const esp_partition_t pilot{0x3e0000, 0x10000, "gate_access"};
const esp_partition_t oldSpiffs{0x290000, 0x160000, "spiffs", 1, 0x82};
std::vector<esp_partition_t> table;
std::vector<uint8_t> raw(65536, 0xff);
std::map<std::string, std::vector<uint8_t>> blobs;
std::map<std::string, std::vector<uint8_t>> staged;
bool readError = false, initError = false, commitError = false;
int initCount = 0, opens = 0, closes = 0, mode = 0;
}

esp_partition_iterator_t esp_partition_find(int type, int subtype, const char* label) {
  assert(type == ESP_PARTITION_TYPE_ANY && subtype == ESP_PARTITION_SUBTYPE_ANY && !label);
  return table.empty() ? nullptr : table.data();
}
const esp_partition_t* esp_partition_get(esp_partition_iterator_t it) { return it; }
esp_partition_iterator_t esp_partition_next(esp_partition_iterator_t it) {
  return it + 1 == table.data() + table.size() ? nullptr : it + 1;
}
void esp_partition_iterator_release(esp_partition_iterator_t) {}
esp_err_t esp_partition_read(const esp_partition_t*, size_t offset, void* dst, size_t size) {
  assert(offset + size <= raw.size());
  if (readError) return -1;
  memcpy(dst, raw.data() + offset, size);
  return ESP_OK;
}
esp_err_t nvs_flash_init_partition(const char* label) {
  assert(!strcmp(label, "gate_access"));
  ++initCount;
  return initError ? -1 : ESP_OK;
}
esp_err_t nvs_open_from_partition(const char* label, const char* ns, int access, nvs_handle_t* handle) {
  assert(!strcmp(label, "gate_access") && !strcmp(ns, "access"));
  mode = access;
  *handle = ++opens;
  return ESP_OK;
}
esp_err_t nvs_get_blob(nvs_handle_t, const char* name, void* dst, size_t* size) {
  assert(mode == NVS_READONLY);
  auto it = blobs.find(name);
  if (it == blobs.end()) return ESP_ERR_NVS_NOT_FOUND;
  if (*size < it->second.size()) return -1;
  *size = it->second.size();
  memcpy(dst, it->second.data(), *size);
  return ESP_OK;
}
esp_err_t nvs_set_blob(nvs_handle_t, const char* name, const void* src, size_t size) {
  assert(mode == NVS_READWRITE);
  auto* bytes = static_cast<const uint8_t*>(src);
  staged[name] = std::vector<uint8_t>(bytes, bytes + size);
  return ESP_OK;
}
esp_err_t nvs_commit(nvs_handle_t) {
  if (commitError) return -1;
  for (const auto& entry : staged) blobs[entry.first] = entry.second;
  return ESP_OK;
}
void nvs_close(nvs_handle_t) {
  staged.clear();
  ++closes;
}

int main() {
  auto readOnly = pilot;
  readOnly.readonly = true;
  const std::vector<std::vector<esp_partition_t>> invalid = {
    {}, {oldSpiffs}, {oldSpiffs, pilot}, {pilot, pilot}, {readOnly},
    {{0x3d0000, 0x10000, "gate_access"}}, {{0x3e0000, 0x9000, "gate_access"}},
    {{0x3e0000, 0x10000, "gate_access", 0, 2}}, {{0x3e0000, 0x10000, "gate_access", 1, 0x82}}
  };
  uint8_t data[2] = {1, 2};
  size_t size;
  for (auto& partitions : invalid) {
    table = partitions;
    NvsStore store;
    assert(!store.pristine());
    assert(store.read(Record::Primary, data, sizeof(data), size) == Read::Error);
    assert(!store.write(Record::Primary, data, sizeof(data)));
  }
  assert(!initCount && !opens);
  table = {{0x9000, 0x5000, "nvs"}, {0x290000, 0x150000, "spiffs", 1, 0x82}, pilot};
  NvsStore store;
  assert(store.pristine() && !initCount);
  readError = true;
  assert(!store.pristine());
  readError = false;
  raw.back() = 0;
  assert(!store.pristine());
  initError = true;
  assert(store.read(Record::Primary, data, sizeof(data), size) == Read::Error && !opens);
  initError = false;
  assert(store.read(Record::Primary, data, sizeof(data), size) == Read::Missing);
  commitError = true;
  assert(!store.write(Record::Primary, data, sizeof(data)));
  commitError = false;
  NvsStore reopened;
  assert(reopened.read(Record::Primary, data, sizeof(data), size) == Read::Missing);
  for (auto key : {Record::Primary, Record::Mirror, Record::Seal,
                   Record::PedPrimary, Record::PedMirror, Record::PedSeal}) {
    assert(store.write(key, data, sizeof(data)));
    assert(store.read(key, data, 1, size) == Read::Error);
    assert(store.read(key, data, sizeof(data), size) == Read::Found && size == sizeof(data));
  }
  assert(blobs.size() == 6 && opens == closes);
}
