/*
 * RicohSession: the link, GATT and feature flows every Bluetooth RICOH GR shares (portable,
 * D-128), on a RicohLink.
 *
 * Flow and timings ported from R-Core-2 (main/ricoh_ble_client.cpp,
 * main/cameras/gr4/Gr4LegacyPairingStrategy.cpp), rewritten for ESP-IDF, verified on a GR IV
 * in M1 (docs/PLAN.md); moved from RicohGR4 to Ricoh for the GR III (docs/gr3_plan.md 3.1) and
 * from Ricoh here so host tests run them against a fake camera (docs/fake_camera_plan.md).
 * Steps, timings and log text are those of Ricoh (log tag Ricoh). It reads and writes the
 * model's handle table (0 = the model has no such characteristic); a model hooks in through
 * Hooks (the GR III: passkey entry, handle discovery and cache).
 * Errors go to the camera's lastError string. Blocking API: the camera control task only;
 * capture notifications may arrive from another task.
 */
#pragma once

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

#include "RicohGpsInfo.h"
#include "RicohGr4Protocol.h"
#include "RicohHandles.h"
#include "RicohLink.h"
#include "RicohShooting.h"
#include "RicohWlanInfo.h"
#include "portable/CameraFeatures.h"

namespace SnapBadge {

class RicohSession:
#ifdef SNAPBADGE_GPS_WRITER
    public IGpsWriter,
#endif
    public IWlanControl,
    public ICameraClock {
 public:
  // Timeouts (tech plan section 4, R-Core-2 main/config.h)
  static constexpr uint32_t kPairConnectTimeoutMs = 8000;
  static constexpr uint32_t kFastConnectTimeoutMs = 6000;  // saved camera, direct connect
  static constexpr uint32_t kPairSecurityWaitMs = 7000;
  // Tech plan: 1.5 s; relaxed to 3 s after repeated timeouts on the first link (D-021).
  static constexpr uint32_t kBondedSecurityWaitMs = 3000;
  static constexpr uint32_t kBondPersistSettleMs = 1000;
  static constexpr uint32_t kHandleWriteTimeoutMs = 3000;
  static constexpr uint32_t kHandleReadTimeoutMs = 2500;
  static constexpr uint32_t kCredentialWaitMs = 10000;
  static constexpr uint32_t kCredentialPollMs = 500;
  static constexpr uint32_t kPollMs = 10;
  static constexpr uint32_t kSecurityPollMs = 50;
  // The link may be cleared before its disconnect reason arrives: wait this long for it.
  static constexpr uint32_t kDisconnectReasonWaitMs = 200;

  // What a model adds to the shared flow (defaults: the GR IV, nothing to add).
  class Hooks {
   public:
    virtual ~Hooks() = default;
    // Pairing: how long to wait for encryption (the GR III adds the user's passkey entry).
    virtual uint32_t pairSecurityWaitMs() const { return kPairSecurityWaitMs; }
    // Polled while waiting for encryption; false ends the connect (with the error set).
    virtual bool securityStep(uint32_t elapsedMs) {
      (void)elapsedMs;
      return true;
    }
    // Once the bond is in place, before any handle is used: a model without fixed handles
    // finds them here. False ends the connect (with the error set).
    virtual bool prepareHandles(bool pairNew) {
      (void)pairNew;
      return true;
    }
    // A request named a handle the camera does not have (ATT 0x01 / 0x0A); the link is
    // dropped after this, outside a connect, except for the optional clock (D-137).
    virtual void staleHandle() {}
  };

  // Capture Status notifications (subscribed on connect). Each notification bumps a
  // sequence number and records its value and arrival time, so callers can poll.
  struct CaptureEvent {
    uint32_t sequence = 0;
    uint32_t timeMs = 0;
    RicohGr4::CaptureStatus status;
  };

  RicohSession(RicohLink &link, std::string &lastError, const RicohHandles &handles)
      : m_Link(link), m_LastError(lastError), m_Handles(handles) {}
  RicohSession(const RicohSession &) = delete;
  RicohSession &operator=(const RicohSession &) = delete;

  void setHooks(Hooks *hooks) { m_Hooks = hooks != nullptr ? hooks : &m_NoHooks; }
  RicohLink &link() { return m_Link; }
  RicohHandles &handles() { return m_Handles; }
  const std::string &lastError() const { return m_LastError; }
  void setError(const std::string &error) { m_LastError = error; }

  // The camera's connect: security, link, encryption, bond persistence, the model's
  // handles, the power gate on a reconnect (D-084) and the capture status subscription.
  // On false the caller ends the link (Camera::connect()).
  bool connect(bool pairNew, const std::string &name);

  // True if the last failed connect used a stored bond (the camera may have dropped our keys).
  bool lastConnectUsedBond() const { return m_LastConnectUsedBond; }
  // True if the camera ended the link during encryption in the last connect (keys refused?),
  // as opposed to a timeout or not being reachable. A link lost to a supervision timeout
  // (0x208: the camera stopped answering, e.g. off or asleep) is not a refusal (D-013).
  bool securityRejected() const { return m_SecurityRejected; }
  // True if the last reconnect reached the camera but it reported power off; the link was
  // closed, since a powered-off GR accepts the link yet refuses to shoot (D-084).
  bool lastConnectFoundPowerOff() const { return m_PowerOff; }

  // A handle of 0 (the model has no such characteristic) fails with a reason.
  bool readHandle(uint16_t handle, bool longRead, std::vector<uint8_t> &value);
  bool readHandleAuto(uint16_t handle, std::vector<uint8_t> &value);
  bool writeHandle(uint16_t handle, const uint8_t *data, size_t length);

  bool readPowerState(RicohGr4::PowerState &state);
  // Model for the camera's name, e.g. "GR IV" (D-087); false if unreadable or empty.
  bool readModelName(std::string &name);
  bool readOperationMode(RicohGr4::OperationMode &mode);
  bool setWlan(bool on);
  // Raw value of the WLAN switch: 0x01 = on, 0x00 = off.
  bool readWlanSwitch(uint8_t &value);
  bool readWlanCredentials(WlanCredentials &out, uint32_t timeoutMs = kCredentialWaitMs);
#ifdef SNAPBADGE_GPS_WRITER
  // Camera GEO Tag setting: 0x01 = record location, 0x00 = off.
  bool readGeoTag(uint8_t &value);
  bool enableGeoTag();
  // Write the GPS Information characteristic only (never the WLAN switch), with
  // response: true once the camera acknowledged it (no read-back, D-047).
  bool writeGpsInfo(const RicohGr4::GpsInfoPayload &payload);
#endif

  // Shooting
  bool readDriveMode(RicohGr4::DriveMode &mode);
  bool writeDriveMode(const RicohGr4::DriveMode &mode);
  bool sendOperation(RicohGr4::OperationCode code, RicohGr4::OperationParameter parameter);
  CaptureEvent lastCaptureEvent() const;

#ifdef SNAPBADGE_GPS_WRITER
  // IGpsWriter: the first write on each link checks the GEO Tag setting and switches it on
  // (D-034); the write itself is acknowledged by the camera (D-047).
  GpsResult write(const GeoPoint &point, const UtcTime &utc) override;
#endif
  bool readLocalTime(std::tm &out) override;
  // IWlanControl: power / operation mode gate (R-Core-2), WLAN on + credentials, WLAN off.
  WlanError checkReady() override;
  WlanError enable(WlanCredentials &out) override;
  bool disable() override;

 private:
  bool readByte(uint16_t handle, uint8_t &value);
  // disconnectsBefore: disconnectCount() before this connect, to read this link's reason.
  bool waitForEncryption(uint32_t timeoutMs, uint32_t disconnectsBefore);
  // A GATT request timed out or named a stale handle: drop the link (left to the caller of
  // connect() while inside connect()).
  void dropAfterTimeout();
  // ATT "invalid handle" / "attribute not found": tell the model, drop the link.
  void checkStaleHandle(int status);
  bool subscribeCaptureStatus();
  void onCaptureStatus(const uint8_t *data, size_t length);

  RicohLink &m_Link;
  std::string &m_LastError;
  RicohHandles m_Handles;
  Hooks m_NoHooks;
  Hooks *m_Hooks = &m_NoHooks;
  bool m_LastConnectUsedBond = false;
  bool m_SecurityRejected = false;
  bool m_PowerOff = false;
  bool m_InConnect = false;  // control task only, like connect()
#ifdef SNAPBADGE_GPS_WRITER
  // GEO Tag checked on this link (cleared by every connect; a re-paired camera is a new
  // object). Control task only.
  bool m_GeoTagChecked = false;
#endif
  // Written from the notifying task, read from the control task.
  std::atomic<uint32_t> m_CaptureSequence {0};
  std::atomic<uint32_t> m_CaptureTimeMs {0};
  std::atomic<uint16_t> m_CaptureRaw {0};  // capturing | countdown << 8
};

}  // namespace SnapBadge
