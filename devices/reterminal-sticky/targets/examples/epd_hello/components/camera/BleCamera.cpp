/*
 * BleCamera: see BleCamera.h. Moved from Camera.cpp (ported from furble
 * lib/furble/Camera.cpp, MIT, Copyright (c) 2020 Guo-Rong Koh).
 */
#include "BleCamera.h"

#include <esp_log.h>

namespace SnapBadge {

namespace {

constexpr const char *TAG = "Camera";
// Transmit power as R-Core-2 / the M1 driver (+9 dBm).
constexpr esp_power_level_t kTxPower = ESP_PWR_LVL_P9;

}  // namespace

BleCamera::~BleCamera() {
  // The client is owned by NimBLE; make sure it no longer calls back into this object.
  if (m_Client != nullptr) {
    m_Client->setClientCallbacks(nullptr, false);
  }
}

bool BleCamera::initBle(const char *deviceName) {
  if (NimBLEDevice::isInitialized()) {
    return true;
  }
  if (!NimBLEDevice::init(deviceName)) {
    ESP_LOGE(TAG, "NimBLE init failed");
    return false;
  }
  NimBLEDevice::setPowerLevel(kTxPower);
  ESP_LOGI(TAG, "NimBLE initialized");
  return true;
}

void BleCamera::deleteBond(uint64_t address, uint8_t addressType) {
  NimBLEDevice::deleteBond(NimBLEAddress(address, addressType));
}

bool BleCamera::isConnected() const {
  return Camera::isConnected() && m_Client != nullptr && m_Client->isConnected();
}

void BleCamera::onConnect(NimBLEClient *) {
  linkUp();
}

void BleCamera::onDisconnect(NimBLEClient *, int reason) {
  linkDown(reason);
}

}  // namespace SnapBadge
