#pragma once

#include "application/record_store.h"

namespace access_v2 {

class NvsStore final : public Store {
 public:
  bool pristine() override;
  Read read(Record record, uint8_t* data, size_t capacity, size_t& size) override;
  bool write(Record record, const uint8_t* data, size_t size) override;

 private:
  bool initialize();
  bool initialized_ = false;
};

}
