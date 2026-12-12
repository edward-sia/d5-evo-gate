#pragma once
#include <stddef.h>
#include <stdint.h>

using esp_err_t = int;
constexpr int ESP_OK = 0;
constexpr int ESP_PARTITION_TYPE_ANY = 255;
constexpr int ESP_PARTITION_SUBTYPE_ANY = 255;
constexpr int ESP_PARTITION_TYPE_DATA = 1;
constexpr int ESP_PARTITION_SUBTYPE_DATA_NVS = 2;

struct esp_partition_t {
  uint32_t address, size;
  const char* label;
  int type = ESP_PARTITION_TYPE_DATA;
  int subtype = ESP_PARTITION_SUBTYPE_DATA_NVS;
  bool readonly = false;
};
using esp_partition_iterator_t = const esp_partition_t*;
esp_partition_iterator_t esp_partition_find(int, int, const char*);
const esp_partition_t* esp_partition_get(esp_partition_iterator_t);
esp_partition_iterator_t esp_partition_next(esp_partition_iterator_t);
void esp_partition_iterator_release(esp_partition_iterator_t);
esp_err_t esp_partition_read(const esp_partition_t*, size_t, void*, size_t);
