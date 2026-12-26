/*
 * RicohGR2: a RICOH GR II, Wi-Fi only (D-104).
 *
 * No Bluetooth: the camera is reached on its own hotspot, which the user switches on at the
 * camera; the badge only joins it for the live view. Its identity is the hotspot BSSID, and its
 * SSID and passphrase are saved in NVS by CameraList (D-104 D1), entered once on a phone (stage
 * 4c). "Connected" means "ready to join when the live view opens" (D-104 Q1): connect() only
 * checks that the hotspot is saved, so the GR II never drops a link the control task sees.
 * Features: the live view WLAN (the saved hotspot; nothing is sent to the camera to switch it
 * off, D-104 D5: v1/device/finish powers it off) and the selfie requests (RicohGR2Selfie).
 * No shutter, location or finder (D-104 D3, D4). Control task only.
 */
#pragma once

#include <memory>

#include "Camera.h"
#include "RicohGR2Selfie.h"
#include "portable/CameraRegistry.h"

namespace SnapBadge {

class RicohGR2: public Camera, private IWlanControl {
 public:
  static constexpr const char *kDefaultName = "GR II";

  explicit RicohGR2(const CameraRecord &record);

  IWlanControl *wlan() override { return this; }
  ISelfieApi *selfieApi() override { return &m_Selfie; }

  // The GR II driver for CameraRegistry: create, pair (a camera the setup portal confirmed;
  // its hotspot saved first), confirmOnHotspot (GET v1/constants/device names a GR II);
  // nothing to discover over Bluetooth and no finder watch.
  static const CameraDriver &driver();
  static std::unique_ptr<Camera> pair(const DiscoveredCamera &found);

 protected:
  bool _connect(bool pairNew) override;
  void _disconnect() override;

 private:
  WlanError checkReady() override { return WlanError::None; }
  // The saved hotspot; CredentialsFailed if none is saved.
  WlanError enable(WlanCredentials &out) override;
  bool disable() override { return true; }

  RicohGR2Selfie m_Selfie;
};

}  // namespace SnapBadge
