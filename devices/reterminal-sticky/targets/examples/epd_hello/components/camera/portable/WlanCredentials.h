/*
 * WlanCredentials: a camera hotspot the badge joins (portable, host-tested).
 *
 * Brand neutral (D-102): IWlanControl (CameraFeatures.h) fills it, the Wi-Fi station joins
 * it. How a brand reads it is the brand's business (GR IV: lib/ricoh/portable/RicohWlanInfo).
 * Fields from R-Core-2 (main/ricoh_ble_client.cpp). The passphrase is kept in RAM only and
 * must never be logged or persisted (CLAUDE.md section 4).
 */
#pragma once

#include <cstdint>
#include <string>

namespace SnapBadge {

struct WlanCredentials {
  std::string ssid;
  std::string passphrase;
  std::string bssid;          // "AA:BB:CC:DD:EE:FF" when known
  int securityType = -1;      // raw byte from the camera, -1 = not read
  uint16_t frequencyMhz = 0;  // 2.4 GHz only (ESP32-S3), 0 = unknown / not 2.4 GHz
  uint8_t channel = 0;
  bool encryptedPassphrase = false;
  bool valid = false;
};

}  // namespace SnapBadge
