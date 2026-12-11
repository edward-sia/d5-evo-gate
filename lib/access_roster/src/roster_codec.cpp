#include "roster_codec.h"

#include <cstring>

namespace gate_access {
namespace {

const uint8_t kMagic[4] = {'N', 'H', 'R', 1};

// Appends bytes. With a null buffer it only counts, which sizes the output.
class Writer {
 public:
  Writer(uint8_t* out, size_t capacity) : out_(out), capacity_(capacity) {}
  size_t size() const { return size_; }

  bool bytes(const void* data, size_t length) {
    if (length > capacity_ - size_) return false;
    if (out_) memcpy(out_ + size_, data, length);
    size_ += length;
    return true;
  }
  bool u8(uint8_t value) { return bytes(&value, 1); }
  bool u16(uint16_t value) { return u8(value >> 8) && u8(value & 0xff); }
  bool u32(uint32_t value) { return u16(value >> 16) && u16(value & 0xffff); }
  bool text(const char* value) {
    const size_t length = strlen(value);
    return length <= 0xff && u8(static_cast<uint8_t>(length)) && bytes(value, length);
  }
  bool device(const Device& d) {
    return bytes(d.id.data(), d.id.size()) && u16(d.certificateSize) &&
           bytes(d.certificate, d.certificateSize) && text(d.label) && text(d.unit);
  }

 private:
  uint8_t* out_;
  size_t capacity_;
  size_t size_ = 0;
};

class Reader {
 public:
  Reader(const uint8_t* in, size_t size) : in_(in), left_(size) {}
  bool done() const { return left_ == 0; }

  bool bytes(void* out, size_t length) {
    if (length > left_) return false;
    memcpy(out, in_, length);
    in_ += length;
    left_ -= length;
    return true;
  }
  bool u8(uint8_t& value) { return bytes(&value, 1); }
  bool u16(uint16_t& value) {
    uint8_t high, low;
    if (!u8(high) || !u8(low)) return false;
    value = static_cast<uint16_t>((high << 8) | low);
    return true;
  }
  bool u32(uint32_t& value) {
    uint16_t high, low;
    if (!u16(high) || !u16(low)) return false;
    value = (uint32_t(high) << 16) | low;
    return true;
  }
  // Reads a length-prefixed string into a buffer of `capacity` bytes,
  // including the terminator. Embedded NUL bytes are refused.
  bool text(char* out, size_t capacity) {
    uint8_t length;
    if (!u8(length) || length >= capacity || !bytes(out, length)) return false;
    out[length] = 0;
    return strlen(out) == length;
  }
  bool device(Device& d) {
    return bytes(d.id.data(), d.id.size()) && u16(d.certificateSize) &&
           d.certificateSize <= kMaxCertificateBytes && bytes(d.certificate, d.certificateSize) &&
           text(d.label, sizeof(d.label)) && text(d.unit, sizeof(d.unit));
  }

 private:
  const uint8_t* in_;
  size_t left_;
};

bool write(const Roster& roster, Writer& w) {
  if (!roster.provisioned() || !roster.isConsistent()) return false;
  if (!w.bytes(kMagic, sizeof(kMagic)) || !w.u32(roster.revision()) || !w.device(roster.owner()) ||
      !w.u8(static_cast<uint8_t>(roster.tenantCount()))) {
    return false;
  }
  for (size_t i = 0; i < roster.tenantCount(); ++i) {
    const Tenant& t = roster.tenant(i);
    if (!w.device(t.device) || !w.u8(t.enabled ? 1 : 0)) return false;
  }
  return true;
}

}  // namespace

size_t encodedRosterSize(const Roster& roster) {
  Writer counter(nullptr, kEncodedRosterMaxBytes);
  return write(roster, counter) ? counter.size() : 0;
}

size_t encodeRoster(const Roster& roster, uint8_t* out, size_t capacity) {
  if (!out) return 0;
  Writer w(out, capacity);
  return write(roster, w) ? w.size() : 0;
}

bool decodeRoster(const uint8_t* bytes, size_t size, Roster& out) {
  out.clear();
  if (!bytes) return false;

  Reader r(bytes, size);
  uint8_t magic[sizeof(kMagic)];
  uint8_t count;
  bool ok = r.bytes(magic, sizeof(magic)) && memcmp(magic, kMagic, sizeof(kMagic)) == 0 &&
            r.u32(out.revision_) && out.revision_ != 0 && r.device(out.owner_) && r.u8(count) &&
            count <= kMaxTenants;
  for (size_t i = 0; ok && i < count; ++i) {
    Tenant& t = out.tenants_[i];
    uint8_t enabled = 0;
    ok = r.device(t.device) && r.u8(enabled) && enabled <= 1;
    t.enabled = enabled == 1;
  }
  if (ok) {
    out.tenantCount_ = count;
    ok = r.done() && out.isConsistent();
  }
  if (!ok) out.clear();
  return ok;
}

}  // namespace gate_access
