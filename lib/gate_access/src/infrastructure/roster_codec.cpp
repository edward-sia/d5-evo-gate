#include "infrastructure/roster_codec.h"

#include <string.h>

namespace gate_access {
namespace {

const uint8_t kHeader[] = {'N', 'H', 'R', 1};

class Writer {
 public:
  Writer(uint8_t* out, size_t capacity) : out_(out), capacity_(capacity) {}

  void bytes(const void* data, size_t length) {
    if (!ok_ || length > capacity_ - size_) {
      ok_ = false;
      return;
    }
    memcpy(out_ + size_, data, length);
    size_ += length;
  }

  void byte(uint8_t value) { bytes(&value, 1); }

  void text(const char* value) {
    const size_t length = strlen(value);
    byte(static_cast<uint8_t>(length));
    bytes(value, length);
  }

  size_t finish() const { return ok_ ? size_ : 0; }

 private:
  uint8_t* out_;
  size_t capacity_;
  size_t size_ = 0;
  bool ok_ = true;
};

class Reader {
 public:
  Reader(const uint8_t* bytes, size_t size) : bytes_(bytes), size_(size) {}

  bool bytes(void* out, size_t length) {
    if (length > size_ - offset_) return false;
    memcpy(out, bytes_ + offset_, length);
    offset_ += length;
    return true;
  }

  bool byte(uint8_t& value) { return bytes(&value, 1); }

  bool text(char* out, size_t maxBytes) {
    uint8_t length;
    if (!byte(length) || length > maxBytes || !bytes(out, length)) return false;
    out[length] = 0;
    return strlen(out) == length;
  }

  bool atEnd() const { return offset_ == size_; }

 private:
  const uint8_t* bytes_;
  size_t size_;
  size_t offset_ = 0;
};

void writeDevice(Writer& out, const Device& device) {
  out.bytes(device.id().data(), device.id().size());
  out.text(device.label());
  out.text(device.unit());
}

bool readDevice(Reader& in, Device& device) {
  DeviceId id;
  char label[kMaxLabelBytes + 1];
  char unit[kMaxUnitBytes + 1];
  return in.bytes(id.data(), id.size()) && in.text(label, kMaxLabelBytes) &&
         in.text(unit, kMaxUnitBytes) && Device::create(id, label, unit, device);
}

bool readTenant(Reader& in, const DeviceId& owner, Roster& out) {
  Device device;
  uint8_t enabled;
  if (!readDevice(in, device) || !in.byte(enabled) || enabled > 1) return false;
  if (out.role(device.id()) != Role::None || !out.grant(owner, device).changed) return false;
  return enabled || out.setEnabled(owner, device.id(), false).changed;
}

bool readRoster(Reader& in, Roster& out) {
  uint8_t header[sizeof(kHeader)];
  Device owner;
  uint8_t count;
  if (!in.bytes(header, sizeof(header)) || memcmp(header, kHeader, sizeof(kHeader)) != 0) return false;
  if (!readDevice(in, owner) || !out.provision(owner).changed) return false;
  if (!in.byte(count) || count > kMaxTenants) return false;
  for (uint8_t i = 0; i < count; ++i) {
    if (!readTenant(in, owner.id(), out)) return false;
  }
  return in.atEnd();
}

}  // namespace

size_t encodeRoster(const Roster& roster, uint8_t* out, size_t capacity) {
  if (!roster.provisioned()) return 0;
  Writer writer(out, capacity);
  writer.bytes(kHeader, sizeof(kHeader));
  writeDevice(writer, roster.owner());
  writer.byte(static_cast<uint8_t>(roster.tenantCount()));
  for (size_t i = 0; i < roster.tenantCount(); ++i) {
    writeDevice(writer, roster.tenant(i).device);
    writer.byte(roster.tenant(i).enabled ? 1 : 0);
  }
  return writer.finish();
}

bool decodeRoster(const uint8_t* bytes, size_t size, Roster& out) {
  out = Roster();
  Reader reader(bytes, size);
  if (readRoster(reader, out)) return true;
  out = Roster();
  return false;
}

}  // namespace gate_access
