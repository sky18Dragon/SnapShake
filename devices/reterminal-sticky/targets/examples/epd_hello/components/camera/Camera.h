/*
 * Camera: one saved or discovered camera (furble class hierarchy).
 *
 * Ported from furble (lib/furble/Camera.{h,cpp}, MIT, Copyright (c) 2020 Guo-Rong Koh):
 * brand classes implement _connect() / _disconnect(). SnapBadge changes: identity as a
 * CameraRecord for the saved list, a disconnect counter so the control task can notice the
 * camera dropping the link, shutter / focus / geodata as feature interfaces (D-102). The
 * Bluetooth link (NimBLE client and callbacks) is in BleCamera, so a Wi-Fi only camera does
 * not carry one (D-105).
 */
#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>

#include "portable/CameraFeatures.h"
#include "portable/CameraRecords.h"

namespace SnapBadge {

class Camera {
 public:
  enum class Type : uint32_t {
    RicohGr4 = 9,   // furble Type::RICOH
    RicohGr2 = 10,  // Wi-Fi only (D-104)
    RicohGr3 = 11,  // GR III family, passkey pairing (D-106 G4)
  };

  virtual ~Camera() = default;

  // pairNew: forget any stored pairing first and pair from scratch.
  bool connect(bool pairNew);
  void disconnect();
  virtual bool isConnected() const { return m_Connected.load(); }

  Type type() const { return m_Type; }
  const std::string &name() const { return m_Name; }
  void setName(const std::string &name) { m_Name = name; }
  IdentityKind identityKind() const { return m_Kind; }
  // 48-bit identity: BLE address, or the hotspot BSSID of a Wi-Fi camera.
  uint64_t address() const { return m_Address; }
  uint8_t addressType() const { return m_AddressType; }
  CameraRecord record() const;

  // Bumped on every link loss (any side); the control task compares it to notice drops.
  uint32_t disconnectCount() const { return m_DisconnectCount.load(); }
  int lastDisconnectReason() const { return m_LastDisconnectReason.load(); }
  const std::string &lastError() const { return m_LastError; }

  // What this model can do (D-102): nullptr when it has no such feature. The objects belong
  // to the camera and live as long as it; use them on the camera control task only.
  virtual IShutter *shutter() { return nullptr; }
  virtual IGpsWriter *gps() { return nullptr; }
  virtual ICameraClock *clock() { return nullptr; }
  virtual IWlanControl *wlan() { return nullptr; }
  virtual ILinkRssi *linkRssi() { return nullptr; }
  virtual ILinkTiming *linkTiming() { return nullptr; }
  virtual ISelfieApi *selfieApi() { return nullptr; }

  // Why the last connect failed, as far as the model can tell (D-102); the wording is the
  // caller's. Meaningful only right after a failed connect.
  enum class ConnectFailure : uint8_t {
    Other,         // not reached, timed out, or the model cannot tell
    PoweredOff,    // reached, but the camera is off; the link was closed (D-084)
    BondRejected,  // the camera refused our stored keys (re-paired elsewhere?) (D-013)
  };
  virtual ConnectFailure lastConnectFailure() const { return ConnectFailure::Other; }

 protected:
  Camera(Type type, const CameraRecord &record);

  virtual bool _connect(bool pairNew) = 0;
  virtual void _disconnect() = 0;

  // The link came up / went down (any side); called by the link layer.
  void linkUp() { m_Connected = true; }
  void linkDown(int reason);

  std::string m_Name;
  IdentityKind m_Kind = IdentityKind::BleAddress;
  uint64_t m_Address = 0;
  uint8_t m_AddressType = 0;
  std::string m_LastError;

 private:
  const Type m_Type;
  mutable std::mutex m_Mutex;
  std::atomic<bool> m_Connected {false};
  std::atomic<uint32_t> m_DisconnectCount {0};
  std::atomic<int> m_LastDisconnectReason {0};
};

}  // namespace SnapBadge
