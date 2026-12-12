#pragma once
#include <stddef.h>
#include <stdint.h>

namespace transport {
void setupBluetooth();
void advertise();
void disconnectPeer(uint16_t id);
bool indicateFrame(uint16_t id, uint8_t* bytes, size_t size);
}
