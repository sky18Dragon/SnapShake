/*
 * Ricoh: what every Bluetooth RICOH GR shares (furble class hierarchy, D-011).
 *
 * Ported from furble (lib/furble/Ricoh.{h,cpp}, MIT, Copyright (c) 2020 Guo-Rong Koh):
 * advertising match, pairing callbacks (numeric comparison confirmed, passkey
 * display), saved identity. Scan scoring from R-Core-2 (main/ricoh_ble_client.cpp).
 * The link, encryption wait, GATT reads and writes, the power / mode gate, location, WLAN and
 * capture status are RicohSession's (portable, D-128), on this class's NimBLE implementation
 * of RicohLink (BleLink); the Bluetooth shutter is RicohShutter on the same session.
 * A model gives its handle table, its pairing method (applySecurity), its passkey and, if it
 * needs them, RicohSession::Hooks.
 * Blocking API: call from the camera control task only.
 */
#pragma once

#include <NimBLEAdvertisedDevice.h>

#include <cstdint>
#include <string>
#include <vector>

#include "BleCamera.h"
#include "RicohGR4Selfie.h"
#include "portable/CameraRegistry.h"
#include "portable/RicohAdvert.h"
#include "portable/RicohHandles.h"
#include "portable/RicohLink.h"
#include "portable/RicohSession.h"
#include "portable/RicohShutter.h"

namespace SnapBadge {

struct RicohScanResult {
  bool found = false;
  NimBLEAddress address;
  std::string name;
  int rssi = -127;
  uint8_t modelCode = RicohAdvert::kNoModelCode;  // from the scan response (D-106 G3)
};

// The Bluetooth RICOH models; the Wi-Fi only GR II derives from Camera directly. The features
// the connection service sees (D-102) are the interfaces below.
class Ricoh: public BleCamera, private ILinkRssi, private ILinkTiming {
 public:
  static constexpr uint32_t kScanMs = 5000;

  IShutter *shutter() override { return &m_Shutter; }
#ifdef SNAPBADGE_GPS_WRITER
  IGpsWriter *gps() override { return &m_Session; }
#endif
  ICameraClock *clock() override { return &m_Session; }
  IWlanControl *wlan() override { return &m_Session; }
  ILinkRssi *linkRssi() override { return this; }
  ILinkTiming *linkTiming() override { return this; }
  ISelfieApi *selfieApi() override { return &m_Selfie; }

  // Advertising looks like a RICOH camera (service UUIDs or name).
  static bool matches(const NimBLEAdvertisedDevice *device);
  // Active scan; the best RICOH candidate (connectable, services, RSSI).
  static RicohScanResult scan(uint32_t durationMs = kScanMs);
  // Active scan; every RICOH candidate, best first (pairing list, design doc 4).
  static std::vector<RicohScanResult> scanAll(uint32_t durationMs = kScanMs);
  // A model driver's discover(): scanAll() keeping this family's cameras and those without a
  // model code (D-106 G3).
  static std::vector<DiscoveredCamera> discoverFamily(Type model, RicohAdvert::Family family);
  static DiscoveredCamera discovered(const RicohScanResult &found, Type model);
  // Finder (tech plan 6.4): a continuous passive scan that records the advertising
  // RSSI of one camera; it never connects and leaves the current link alone. Start /
  // stop on the camera control task; another scan cannot run meanwhile.
  static bool startRssiWatch(const NimBLEAddress &address);
  static void stopRssiWatch();
  static bool rssiWatchRunning();
  // Last advertisement heard from the watched camera: RSSI and esp_timer ms.
  // False if none since the watch started. Any thread.
  static bool watchedRssi(int &rssi, uint32_t &heardAtMs);
  // Diagnosis of a direct connect that timed out: a passive scan for one camera, logged as
  // CONNECT-PROBE (advertising or not, RSSI, connectable). Camera control task; skipped while
  // the finder watch runs.
  static constexpr uint32_t kProbeMs = 3000;
  static void logAdvertising(const NimBLEAddress &address, uint32_t durationMs = kProbeMs);

  // Power off first (D-084 before D-013), as the service used to read them.
  ConnectFailure lastConnectFailure() const override {
    if (m_Session.lastConnectFoundPowerOff()) {
      return ConnectFailure::PoweredOff;
    }
    return m_Session.lastConnectUsedBond() && m_Session.securityRejected()
               ? ConnectFailure::BondRejected
               : ConnectFailure::Other;
  }

  RicohSession &session() { return m_Session; }

  // Finder: RSSI of the live link.
  bool connectionRssi(int &rssi);
  // Link timing in BLE units: interval 1.25 ms, supervision timeout 10 ms.
  using ConnParams = LinkTiming;
  bool readConnParams(ConnParams &out);
  // Request new link timing; the camera may adjust or reject it (applied asynchronously).
  bool requestConnParams(const ConnParams &params);

 protected:
  Ricoh(Type type, const CameraRecord &record, const RicohHandles &handles)
      : BleCamera(type, record),
        m_Link(*this),
        m_Session(m_Link, m_LastError, handles),
        m_Shutter(m_Session, m_Address) {}

  // applySecurity(), then the session's connect.
  bool _connect(bool pairNew) override;
  void _disconnect() override;

  // The model's pairing method (IO capabilities, keys, own address), set before every connect.
  virtual void applySecurity() = 0;
  // The camera's passkey for the display / confirm callbacks.
  virtual uint32_t passkey() const = 0;

  uint32_t onPassKeyDisplay(NimBLEConnInfo &connInfo) override;
  void onConfirmPasskey(NimBLEConnInfo &connInfo, uint32_t pin) override;
  void onAuthenticationComplete(NimBLEConnInfo &connInfo) override;

 private:
  // RicohLink on NimBLE and ESP-IDF (D-128).
  class BleLink final: public RicohLink {
   public:
    explicit BleLink(Ricoh &camera) : m_Camera(camera) {}

    uint32_t nowMs() override;
    void sleepMs(uint32_t ms) override;
    void log(Level level, const char *tag, const char *text) override;
    std::string peerText() override;
    bool isBonded() override;
    bool deleteBond() override;
    bool connect(uint32_t timeoutMs, std::string &error) override;
    bool startSecurity(std::string &error) override;
    bool isConnected() override { return m_Camera.isConnected(); }
    Security security() override;
    uint32_t disconnectCount() override { return m_Camera.disconnectCount(); }
    int lastDisconnectReason() override { return m_Camera.lastDisconnectReason(); }
    void drop() override { m_Camera.disconnect(); }
    GattResult read(uint16_t handle,
                    bool longRead,
                    std::vector<uint8_t> &value,
                    uint32_t timeoutMs) override;
    GattResult write(uint16_t handle,
                     const uint8_t *data,
                     size_t length,
                     uint32_t timeoutMs) override;
    bool discover(const std::string &service,
                  std::vector<RicohGr3::DiscoveredCharacteristic> &out) override;
    bool subscribe(const char *service,
                   const char *characteristic,
                   Notify notify,
                   uint16_t &handle,
                   std::string &error) override;
    bool injectPasskey(uint16_t connection, uint32_t passkey, std::string &error) override;

   private:
    Ricoh &m_Camera;
  };

  // ILinkRssi / ILinkTiming
  bool read(int &rssi) override { return connectionRssi(rssi); }
  bool read(LinkTiming &out) override { return readConnParams(out); }
  bool request(const LinkTiming &timing) override { return requestConnParams(timing); }

  BleLink m_Link;
  RicohSession m_Session;
  RicohShutter m_Shutter;
  RicohGR4Selfie m_Selfie;  // GR III shares the GR IV's HTTP API (D-106 G8)
};

}  // namespace SnapBadge
