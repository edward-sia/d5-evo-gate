#include "access_registry.h"

#include <memory>
#include <new>

#include "roster_codec.h"

namespace gate_access {

AccessRegistry::State AccessRegistry::load() {
  roster_.clear();
  state_ = State::Unavailable;

  // The largest roster is about 15 KiB. Keep it off the loop task's stack.
  std::unique_ptr<uint8_t[]> buffer(new (std::nothrow) uint8_t[kEncodedRosterMaxBytes]);
  if (!buffer) return state_;

  size_t size = 0;
  switch (store_.read(buffer.get(), kEncodedRosterMaxBytes, size)) {
    case StoreRead::Missing:
      state_ = State::Blank;
      break;
    case StoreRead::Found:
      // A damaged record stays Unavailable. Treating it as Blank would let a
      // new Owner be set up over it without an explicit erase.
      if (decodeRoster(buffer.get(), size, roster_)) state_ = State::Ready;
      break;
    case StoreRead::Error:
      break;
  }
  return state_;
}

Role AccessRegistry::role(const DeviceId& id) const {
  return state_ == State::Ready ? roster_.role(id) : Role::None;
}

bool AccessRegistry::mayOpenPedestrian(const DeviceId& id) const {
  return state_ == State::Ready && roster_.mayOpenPedestrian(id);
}

Status AccessRegistry::provision(const Device& owner) {
  if (state_ == State::Unavailable) return Status::Storage;
  if (state_ != State::Blank) return Status::Denied;
  return persist(roster_.provision(owner));
}

Status AccessRegistry::grant(const DeviceId& actor, const Device& device) {
  if (state_ == State::Unavailable) return Status::Storage;
  return persist(roster_.grant(actor, device));
}

Status AccessRegistry::revoke(const DeviceId& actor, const DeviceId& target) {
  if (state_ == State::Unavailable) return Status::Storage;
  return persist(roster_.revoke(actor, target));
}

Status AccessRegistry::setEnabled(const DeviceId& actor, const DeviceId& target, bool enabled) {
  if (state_ == State::Unavailable) return Status::Storage;
  return persist(roster_.setEnabled(actor, target, enabled));
}

Status AccessRegistry::erase() {
  const bool erased = store_.erase();
  return erased && load() == State::Blank ? Status::Ok : Status::Storage;
}

Status AccessRegistry::persist(Roster::Change change) {
  if (change.status != Status::Ok || !change.changed) return change.status;
  if (save()) {
    state_ = State::Ready;
    return Status::Ok;
  }
  load();  // Put memory back to the saved copy.
  return Status::Storage;
}

bool AccessRegistry::save() {
  const size_t size = encodedRosterSize(roster_);
  if (size == 0) return false;
  std::unique_ptr<uint8_t[]> buffer(new (std::nothrow) uint8_t[size]);
  return buffer && encodeRoster(roster_, buffer.get(), size) == size &&
         store_.write(buffer.get(), size);
}

}  // namespace gate_access
