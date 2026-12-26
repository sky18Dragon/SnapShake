/*
 * BleCamera: a camera whose link is a Bluetooth connection (D-105).
 *
 * Moved unchanged out of Camera (ported from furble lib/furble/Camera.{h,cpp}, MIT,
 * Copyright (c) 2020 Guo-Rong Koh): the NimBLE client, its connect / disconnect callbacks
 * and the NimBLE host bring-up. Brand classes with a Bluetooth link derive from it.
 */
#pragma once

#include <NimBLEClient.h>
#include <NimBLEDevice.h>

#include <cstdint>

#include "Camera.h"

namespace SnapBadge {

class BleCamera: public Camera, public NimBLEClientCallbacks {
 public:
  ~BleCamera() override;

  // Bring up the NimBLE host once (device name, TX power).
  static bool initBle(const char *deviceName);
  // Forget the stored bond of a Bluetooth camera, whether or not one exists (furble).
  static void deleteBond(uint64_t address, uint8_t addressType);

  bool isConnected() const override;
  NimBLEAddress bleAddress() const { return NimBLEAddress(m_Address, m_AddressType); }

 protected:
  BleCamera(Type type, const CameraRecord &record) : Camera(type, record) {}

  void onConnect(NimBLEClient *client) override;
  void onDisconnect(NimBLEClient *client, int reason) override;

  NimBLEClient *m_Client = nullptr;
};

}  // namespace SnapBadge
