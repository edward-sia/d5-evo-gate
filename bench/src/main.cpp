// Isolated TLS transport experiment. No gate service, command parser or relay.
#include <Arduino.h>
#include <BLEDevice.h>
#include <BLE2902.h>
#include <BLEServer.h>
#include "runtime.h"

namespace bench {
constexpr char serviceId[] = "92021860-b1b9-4554-90bd-579882a31220";
constexpr char inputId[] = "92021861-b1b9-4554-90bd-579882a31220";
constexpr char outputId[] = "92021862-b1b9-4554-90bd-579882a31220";
BLEServer* server;
BLECharacteristic* output;

class Connections : public BLEServerCallbacks {
  void onConnect(BLEServer* owner, esp_ble_gatts_cb_param_t* event) override {
    if (!acceptPeer(event->connect.conn_id)) {
      owner->disconnect(event->connect.conn_id);
      return;
    }
    owner->updateConnParams(event->connect.remote_bda, 12, 12, 0, 400);
  }
  void onMtuChanged(BLEServer*, esp_ble_gatts_cb_param_t* event) override {
    updateMTU(event->mtu.conn_id, event->mtu.mtu);
  }
  void onDisconnect(BLEServer*, esp_ble_gatts_cb_param_t* event) override {
    releasePeer(event->disconnect.conn_id);
  }
};

class Stream : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic* channel, esp_ble_gatts_cb_param_t* event) override {
    const auto value = channel->getValue();
    receiveFrame(event->write.conn_id, reinterpret_cast<const uint8_t*>(value.data()), value.size());
  }
  // This SDK reports completion synchronously inside indicate().
  void onStatus(BLECharacteristic*, Status status, uint32_t) override {
    completeIndication(connectionId, status == Status::SUCCESS_INDICATE);
  }
};
Connections connections;
Stream stream;

bool indicateFrame(uint16_t, uint8_t* bytes, size_t size) {
  output->setValue(bytes, size);
  output->indicate();
  return true;
}

void advertise() { BLEDevice::startAdvertising(); }
void disconnectPeer(uint16_t id) { server->disconnect(id); }

void setupBluetooth() {
  BLEDevice::init("D5-Bench");
  requireSuccess(BLEDevice::setMTU(maxFrameBytes + 3));
  server = BLEDevice::createServer();
  server->setCallbacks(&connections);
  auto* service = server->createService(serviceId);
  auto* input = service->createCharacteristic(inputId, BLECharacteristic::PROPERTY_WRITE);
  input->setCallbacks(&stream);
  output = service->createCharacteristic(outputId, BLECharacteristic::PROPERTY_INDICATE);
  output->addDescriptor(new BLE2902());
  output->setCallbacks(&stream);
  service->start();
  auto* advertising = BLEDevice::getAdvertising();
  advertising->addServiceUUID(serviceId);
  // The USB-powered bench advertises every 20 ms (32 units of 0.625 ms).
  advertising->setMinInterval(32);
  advertising->setMaxInterval(32);
  BLEDevice::startAdvertising();
}
}  // namespace bench
