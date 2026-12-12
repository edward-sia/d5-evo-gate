#pragma once

#include <map>
#include <string>
#include <vector>

#include <nvs_flash.h>

namespace fake_nvs {

using Blobs = std::map<std::string, std::vector<uint8_t>>;

struct State {
  std::string partition = "gate_access";
  esp_err_t initResult = ESP_OK;
  bool initialized = false;
  bool failCommit = false;
  int erases = 0;
  int openHandles = 0;
  std::map<std::string, Blobs> committed;
  std::string openNamespace;
  nvs_open_mode_t openMode = NVS_READONLY;
  Blobs pending;
};

extern State state;

}  // namespace fake_nvs
