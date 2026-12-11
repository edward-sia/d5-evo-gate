#pragma once
// In-memory NVS for host tests. One partition, one open handle at a time.
#include <map>
#include <string>
#include <vector>

#include <nvs_flash.h>

namespace fake_nvs {

using Blobs = std::map<std::string, std::vector<uint8_t>>;

struct State {
  std::string partition = "gate_access";  // The only partition that exists.
  esp_err_t initResult = ESP_OK;          // Set to an error to model a damaged partition.
  bool initialized = false;
  bool failCommit = false;
  int erases = 0;
  int openHandles = 0;
  std::map<std::string, Blobs> committed;  // Namespace -> key -> bytes.
  std::string openNamespace;
  nvs_open_mode_t openMode = NVS_READONLY;
  Blobs pending;
};

extern State state;

}  // namespace fake_nvs
