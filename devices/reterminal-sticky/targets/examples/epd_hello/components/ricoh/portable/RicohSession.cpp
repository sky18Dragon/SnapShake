/*
 * RicohSession: see RicohSession.h. Moved from Ricoh.cpp (R-Core-2 main/ricoh_ble_client.cpp
 * provenance there) with its steps, timings and log text unchanged (D-128).
 */
#include "RicohSession.h"

namespace SnapBadge {

namespace {

constexpr const char *TAG = "Ricoh";
constexpr size_t kDateTimeSize = 7;
using Level = RicohLink::Level;

// Marks the body of connect(): Camera::connect() holds the camera lock there and tears the
// link down itself on failure, so a GATT timeout must not drop the link (that locks).
class ConnectScope {
 public:
  explicit ConnectScope(bool &flag) : m_Flag(flag) { m_Flag = true; }
  ~ConnectScope() { m_Flag = false; }
  ConnectScope(const ConnectScope &) = delete;
  ConnectScope &operator=(const ConnectScope &) = delete;

 private:
  bool &m_Flag;
};

}  // namespace

bool RicohSession::connect(bool pairNew, const std::string &name) {
  const std::string peer = m_Link.peerText();
  if (pairNew && m_Link.isBonded()) {
    // Explicit user action only (pairing): a stale bond is never deleted automatically.
    if (!m_Link.deleteBond()) {
      m_LastError = "delete bond failed";
      return false;
    }
    logf(m_Link, Level::Info, TAG, "old bond removed for %s", peer.c_str());
  }
  ConnectScope scope(m_InConnect);
#ifdef SNAPBADGE_GPS_WRITER
  m_GeoTagChecked = false;  // a new link: check the GEO Tag again before the next write
#endif
  const bool bonded = m_Link.isBonded();
  m_LastConnectUsedBond = bonded;
  m_SecurityRejected = false;
  m_PowerOff = false;

  const uint32_t disconnectsBefore = m_Link.disconnectCount();
  const uint32_t start = m_Link.nowMs();
  logf(m_Link, Level::Info, TAG, "connect %s addr=%s bonded=%d pair=%d", name.c_str(), peer.c_str(),
       bonded, pairNew);
  std::string error;
  if (!m_Link.connect(pairNew ? kPairConnectTimeoutMs : kFastConnectTimeoutMs, error)) {
    m_LastError = error;
    return false;
  }
  if (!m_Link.startSecurity(error)) {
    m_LastError = error;
    return false;
  }
  if (!waitForEncryption(bonded ? kBondedSecurityWaitMs : m_Hooks->pairSecurityWaitMs(),
                         disconnectsBefore)) {
    return false;
  }

  // GR IV may report encryption before the new bond is persisted (R-Core-2).
  const uint32_t settleStart = m_Link.nowMs();
  while (m_Link.isConnected() && !m_Link.security().bonded
         && (m_Link.nowMs() - settleStart) < kBondPersistSettleMs) {
    m_Link.sleepMs(kPollMs);
  }
  if (!m_Link.isConnected()) {
    m_LastError = "BLE lost before bond persistence";
    return false;
  }
  const RicohLink::Security info = m_Link.security();
  if (!info.bonded) {
    m_LastError = "bond persistence timeout";
    return false;
  }
  if (!m_Hooks->prepareHandles(pairNew)) {
    return false;
  }
  // D-084: a powered-off GR IV still accepts a bonded link (and location writes) but
  // refuses to shoot, so "connected" would not be true. Pairing needs the camera on.
  // Switched off it still reports power 0x01; its operation mode tells the standby
  // apart (BLE startup / power-off transfer, the R-Core-2 WLAN gate). The GR III does
  // the same (docs/gr3_research.md 6.1).
  if (!pairNew) {
    RicohGr4::PowerState power = RicohGr4::PowerState::Unknown;
    if (!readPowerState(power)) {
      m_LastError = "power read after connect: " + m_LastError;
      return false;
    }
    RicohGr4::OperationMode mode = RicohGr4::OperationMode::Unknown;
    const bool modeRead = power == RicohGr4::PowerState::On && readOperationMode(mode);
    if (power != RicohGr4::PowerState::On || !RicohGr4::operationModeAllowsWlan(mode, modeRead)) {
      m_PowerOff = true;
      m_LastError = "camera powered off";
      return false;
    }
  }
  // Shutter results come from the camera's capture status (CLAUDE.md section 4).
  if (!subscribeCaptureStatus()) {
    logf(m_Link, Level::Warn, TAG, "capture status subscribe failed: %s", m_LastError.c_str());
  }
  logf(m_Link, Level::Info, TAG,
       "connected secure total_ms=%lu bonded=%d encrypted=%d authenticated=%d",
       static_cast<unsigned long>(m_Link.nowMs() - start), info.bonded, info.encrypted,
       info.authenticated);
  m_LastError.clear();
  return true;
}

bool RicohSession::waitForEncryption(uint32_t timeoutMs, uint32_t disconnectsBefore) {
  const uint32_t start = m_Link.nowMs();
  while (m_Link.isConnected() && (m_Link.nowMs() - start) < timeoutMs) {
    if (m_Link.security().encrypted) {
      return true;
    }
    if (!m_Hooks->securityStep(m_Link.nowMs() - start)) {
      return false;
    }
    m_Link.sleepMs(kSecurityPollMs);
  }
  if (m_Link.isConnected()) {
    m_LastError = "BLE security timeout";
    return false;
  }
  const uint32_t lostAt = m_Link.nowMs();
  while (m_Link.disconnectCount() == disconnectsBefore
         && (m_Link.nowMs() - lostAt) < kDisconnectReasonWaitMs) {
    m_Link.sleepMs(kPollMs);
  }
  // Only a link the camera itself ended counts as refusing our keys (D-013); a timeout or
  // an unknown reason asks the user to retry.
  const bool reasonKnown = m_Link.disconnectCount() != disconnectsBefore;
  const bool timedOut =
      reasonKnown && m_Link.lastDisconnectReason() == RicohLink::kReasonSupervisionTimeout;
  m_SecurityRejected = reasonKnown && !timedOut;
  m_LastError = timedOut      ? "BLE lost during security: camera not answering"
                : reasonKnown ? "BLE lost during security"
                              : "BLE lost during security: reason unknown";
  return false;
}

void RicohSession::dropAfterTimeout() {
  if (!m_InConnect) {
    m_Link.drop();
  }
}

bool RicohSession::readHandle(uint16_t handle, bool longRead, std::vector<uint8_t> &value) {
  value.clear();
  if (handle == 0) {
    m_LastError = "characteristic not on this model";
    return false;
  }
  if (!m_Link.isConnected()) {
    m_LastError = "BLE not connected";
    return false;
  }
  const RicohLink::GattResult result = m_Link.read(handle, longRead, value, kHandleReadTimeoutMs);
  switch (result.kind) {
    case RicohLink::GattResult::Kind::Ok:
      return true;
    case RicohLink::GattResult::Kind::StartFailed:
      m_LastError = "read start failed rc=" + std::to_string(result.code);
      return false;
    case RicohLink::GattResult::Kind::Timeout:
      m_LastError = "read timeout";
      dropAfterTimeout();
      return false;
    case RicohLink::GattResult::Kind::Failed:
      break;
  }
  value.clear();
  m_LastError = "read failed status=" + std::to_string(result.code);
  checkStaleHandle(result.code);
  return false;
}

bool RicohSession::readHandleAuto(uint16_t handle, std::vector<uint8_t> &value) {
  if (readHandle(handle, true, value)) {
    return true;
  }
  // Short attributes reject long reads with ATTR_NOT_LONG: retry as a plain read.
  if (m_LastError.find(std::to_string(RicohLink::kAttAttributeNotLong)) == std::string::npos) {
    return false;
  }
  return readHandle(handle, false, value);
}

bool RicohSession::writeHandle(uint16_t handle, const uint8_t *data, size_t length) {
  if (handle == 0) {
    m_LastError = "characteristic not on this model";
    return false;
  }
  if (!m_Link.isConnected()) {
    m_LastError = "BLE not connected";
    return false;
  }
  const RicohLink::GattResult result = m_Link.write(handle, data, length, kHandleWriteTimeoutMs);
  switch (result.kind) {
    case RicohLink::GattResult::Kind::Ok:
      return true;
    case RicohLink::GattResult::Kind::StartFailed:
      m_LastError = "write start failed rc=" + std::to_string(result.code);
      return false;
    case RicohLink::GattResult::Kind::Timeout:
      m_LastError = "write timeout";
      dropAfterTimeout();
      return false;
    case RicohLink::GattResult::Kind::Failed:
      break;
  }
  m_LastError = "write failed status=" + std::to_string(result.code);
  checkStaleHandle(result.code);
  return false;
}

void RicohSession::checkStaleHandle(int status) {
  if (status != RicohLink::kAttInvalidHandle && status != RicohLink::kAttAttributeNotFound) {
    return;
  }
  logf(m_Link, Level::Warn, TAG, "stale handle (status=%d)", status);
  m_Hooks->staleHandle();
  dropAfterTimeout();
}

bool RicohSession::readByte(uint16_t handle, uint8_t &value) {
  std::vector<uint8_t> raw;
  if (!readHandle(handle, false, raw)) {
    return false;
  }
  if (raw.empty()) {
    m_LastError = "empty read";
    return false;
  }
  value = raw[0];
  return true;
}

bool RicohSession::readPowerState(RicohGr4::PowerState &state) {
  std::vector<uint8_t> value;
  if (!readHandle(m_Handles[GattItem::PowerState], false, value)) {
    state = RicohGr4::PowerState::Unknown;
    return false;
  }
  state = RicohGr4::decodePowerState(value.data(), value.size());
  logf(m_Link, Level::Info, TAG, "power state raw=0x%02X", value.empty() ? 0xFF : value[0]);
  return true;
}

bool RicohSession::readModelName(std::string &name) {
  std::vector<uint8_t> value;
  if (!readHandle(m_Handles[GattItem::ModelNumber], false, value)) {
    return false;
  }
  name = RicohGr4::modelDisplayName(value.data(), value.size());
  if (name.empty()) {
    m_LastError = "empty model name";
    return false;
  }
  return true;
}

bool RicohSession::readOperationMode(RicohGr4::OperationMode &mode) {
  std::vector<uint8_t> value;
  if (!readHandle(m_Handles[GattItem::OperationMode], false, value)) {
    mode = RicohGr4::OperationMode::Unknown;
    return false;
  }
  mode = RicohGr4::decodeOperationMode(value.data(), value.size());
  logf(m_Link, Level::Info, TAG, "operation mode raw=0x%02X (%s)", value.empty() ? 0xFF : value[0],
       RicohGr4::operationModeName(mode));
  return true;
}

bool RicohSession::setWlan(bool on) {
  const uint16_t handle = m_Handles[GattItem::WlanSwitch];
  const uint8_t payload = on ? RicohGr4::kWlanOn : RicohGr4::kWlanOff;
  if (!writeHandle(handle, &payload, 1)) {
    return false;
  }
  logf(m_Link, Level::Info, TAG, "WLAN %s written to handle 0x%04X", on ? "ON" : "OFF", handle);
  return true;
}

bool RicohSession::readWlanSwitch(uint8_t &value) {
  return readByte(m_Handles[GattItem::WlanSwitch], value);
}

#ifdef SNAPBADGE_GPS_WRITER
bool RicohSession::readGeoTag(uint8_t &value) {
  return readByte(m_Handles[GattItem::GeoTag], value);
}

bool RicohSession::enableGeoTag() {
  const uint16_t handle = m_Handles[GattItem::GeoTag];
  if (!writeHandle(handle, &RicohGr4::kGeoTagOn, 1)) {
    return false;
  }
  logf(m_Link, Level::Info, TAG, "GEO tag enabled (handle 0x%04X)", handle);
  return true;
}

// Write with response: the camera's answer is the receipt. No read-back (D-047): it doubled
// the BLE traffic and its timeout dropped the link while the live view loaded the radio.
bool RicohSession::writeGpsInfo(const RicohGr4::GpsInfoPayload &payload) {
  const uint16_t handle = m_Handles[GattItem::GpsInfo];
  if (!writeHandle(handle, payload.data(), payload.size())) {
    return false;
  }
  logf(m_Link, Level::Info, TAG, "GPS info written to handle 0x%04X (%u bytes)", handle,
       static_cast<unsigned>(payload.size()));
  return true;
}
#endif

// D-137: Camera / Date Time is an optional, read-only source of local civil time.
// Unlike a failed control request, a missing clock must not disconnect the camera.
bool RicohSession::readLocalTime(std::tm &out) {
  const uint16_t handle = m_Handles[GattItem::DateTime];
  if (handle == 0 || !m_Link.isConnected()) {
    return false;
  }
  std::vector<uint8_t> data;
  const auto result = m_Link.read(handle, false, data, kHandleReadTimeoutMs);
  if (result.kind != RicohLink::GattResult::Kind::Ok || data.size() != kDateTimeSize) {
    if (result.kind == RicohLink::GattResult::Kind::Failed
        && (result.code == RicohLink::kAttInvalidHandle
            || result.code == RicohLink::kAttAttributeNotFound)) {
      m_Hooks->staleHandle();  // rediscover on the next link, keep this link usable
      m_Handles[GattItem::DateTime] = 0;
    }
    logf(m_Link, Level::Warn, TAG, "clock read: kind=%d status=%d length=%u",
         static_cast<int>(result.kind), result.code, static_cast<unsigned>(data.size()));
    return false;
  }
  // Same calendar bounds as GPS, but the camera gives local time, not UTC.
  const uint16_t year = static_cast<uint16_t>(data[0] | (data[1] << 8));
  if (!RicohGr4::UtcTime {year, data[2], data[3], data[4], data[5], data[6]}.isValid()) {
    return false;
  }
  out = {};
  out.tm_year = year - 1900;
  out.tm_mon = data[2] - 1;
  out.tm_mday = data[3];
  out.tm_hour = data[4];
  out.tm_min = data[5];
  out.tm_sec = data[6];
  out.tm_isdst = -1;
  return true;
}

#ifdef SNAPBADGE_GPS_WRITER
// Moved from the connection service's handle_gps_write() (D-102); same order and logs.
GpsResult RicohSession::write(const GeoPoint &point, const UtcTime &utc) {
  GpsResult result;
  if (!m_GeoTagChecked) {
    uint8_t geoTag = 0xFF;
    if (!readGeoTag(geoTag)) {
      logf(m_Link, Level::Error, TAG, "GEO tag read: %s", m_LastError.c_str());
      result.error = GpsResult::Error::SettingReadFailed;
      return result;
    }
    if (geoTag != RicohGr4::kGeoTagOn) {
      if (!enableGeoTag()) {
        logf(m_Link, Level::Error, TAG, "GEO tag enable: %s", m_LastError.c_str());
        result.error = GpsResult::Error::SettingEnableFailed;
        return result;
      }
      result.settingTurnedOn = true;
    }
    m_GeoTagChecked = true;
  }
  const RicohGr4::UtcTime time {utc.year, utc.month, utc.day, utc.hour, utc.minute, utc.second};
  RicohGr4::GpsInfoPayload payload {};
  if (!RicohGr4::encodeGpsInfo(point, time, payload)) {
    result.error = GpsResult::Error::InvalidFix;
    return result;
  }
  if (!writeGpsInfo(payload)) {
    logf(m_Link, Level::Error, TAG, "GPS write: %s", m_LastError.c_str());
    result.error = GpsResult::Error::WriteFailed;
  }
  return result;
}
#endif

// Moved from the connection service's enable_wlan() (D-102). Gate (R-Core-2): the camera must
// be powered on and not in a standby operation mode.
WlanError RicohSession::checkReady() {
  RicohGr4::PowerState power = RicohGr4::PowerState::Unknown;
  if (!readPowerState(power)) {
    logf(m_Link, Level::Error, TAG, "power read: %s", m_LastError.c_str());
    return WlanError::StateUnreadable;
  }
  if (power != RicohGr4::PowerState::On) {
    return WlanError::PoweredOff;
  }
  RicohGr4::OperationMode mode = RicohGr4::OperationMode::Unknown;
  const bool modeOk = readOperationMode(mode);
  if (!RicohGr4::operationModeAllowsWlan(mode, modeOk)) {
    logf(m_Link, Level::Info, TAG, "WLAN blocked in mode %s", RicohGr4::operationModeName(mode));
    return WlanError::ModeBlocked;
  }
  return WlanError::None;
}

WlanError RicohSession::enable(WlanCredentials &out) {
  if (!setWlan(true)) {
    logf(m_Link, Level::Error, TAG, "WLAN on: %s", m_LastError.c_str());
    return WlanError::SwitchFailed;
  }
  if (!readWlanCredentials(out)) {
    logf(m_Link, Level::Error, TAG, "WLAN credentials: %s", m_LastError.c_str());
    setWlan(false);  // do not leave the camera WLAN on
    return WlanError::CredentialsFailed;
  }
  return WlanError::None;
}

bool RicohSession::disable() {
  return setWlan(false);
}

bool RicohSession::readDriveMode(RicohGr4::DriveMode &mode) {
  std::vector<uint8_t> raw;
  if (!readHandle(m_Handles[GattItem::DriveMode], false, raw)) {
    return false;
  }
  if (!RicohGr4::decodeDriveMode(raw.data(), raw.size(), mode)) {
    m_LastError = "unexpected drive mode length " + std::to_string(raw.size());
    return false;
  }
  logHex(m_Link, TAG, raw.data(), raw.size());
  return true;
}

bool RicohSession::writeDriveMode(const RicohGr4::DriveMode &mode) {
  uint8_t payload[RicohGr4::kDriveModeMaxSize];
  const size_t length = RicohGr4::encodeDriveMode(mode, payload);
  if (!writeHandle(m_Handles[GattItem::DriveMode], payload, length)) {
    return false;
  }
  logf(m_Link, Level::Info, TAG, "drive mode written: first byte 0x%02X (%u bytes)", payload[0],
       static_cast<unsigned>(length));
  return true;
}

bool RicohSession::sendOperation(RicohGr4::OperationCode code,
                                 RicohGr4::OperationParameter parameter) {
  uint8_t payload[RicohGr4::kOperationRequestSize];
  RicohGr4::encodeOperationRequest(code, parameter, payload);
  return writeHandle(m_Handles[GattItem::OperationRequest], payload, sizeof(payload));
}

bool RicohSession::subscribeCaptureStatus() {
  if (!m_Link.isConnected()) {
    m_LastError = "BLE not connected";
    return false;
  }
  uint16_t handle = 0;
  std::string error;
  if (!m_Link.subscribe(
          RicohGr4::kShootingServiceUuid, RicohGr4::kCaptureStatusCharUuid,
          [this](const uint8_t *data, size_t length) { onCaptureStatus(data, length); }, handle,
          error)) {
    m_LastError = "capture status " + error;
    return false;
  }
  logf(m_Link, Level::Info, TAG, "capture status notifications on (handle 0x%04X)", handle);
  return true;
}

void RicohSession::onCaptureStatus(const uint8_t *data, size_t length) {
  RicohGr4::CaptureStatus status;
  if (!RicohGr4::decodeCaptureStatus(data, length, status)) {
    return;
  }
  m_CaptureRaw.store(static_cast<uint16_t>((status.capturing ? 1 : 0) | (status.countdown << 8)));
  m_CaptureTimeMs.store(m_Link.nowMs());
  m_CaptureSequence.fetch_add(1);
}

RicohSession::CaptureEvent RicohSession::lastCaptureEvent() const {
  CaptureEvent event;
  event.sequence = m_CaptureSequence.load();
  event.timeMs = m_CaptureTimeMs.load();
  const uint16_t raw = m_CaptureRaw.load();
  event.status.capturing = (raw & 0xFF) != 0;
  event.status.countdown = static_cast<uint8_t>(raw >> 8);
  return event;
}

bool RicohSession::readWlanCredentials(WlanCredentials &out, uint32_t timeoutMs) {
  struct Item {
    GattItem item;
    Wlan::Field field;
  };
  static constexpr Item kItems[] = {
      {GattItem::WlanSsid,       Wlan::Field::Ssid      },
      {GattItem::WlanPassphrase, Wlan::Field::Passphrase},
      {GattItem::WlanSecurity,   Wlan::Field::Security  },
      {GattItem::WlanFrequency,  Wlan::Field::Frequency },
      {GattItem::WlanBssid,      Wlan::Field::Bssid     },
      // GR III: one raw byte, the channel number; the frequency parser takes 1-14 as a channel.
      {GattItem::WlanChannel,    Wlan::Field::Frequency },
  };

  out = WlanCredentials {};
  const uint32_t start = m_Link.nowMs();
  while ((m_Link.nowMs() - start) < timeoutMs) {
    if (!m_Link.isConnected()) {
      m_LastError = "BLE lost while waiting WLAN credentials";
      return false;
    }
    WlanCredentials current = out;
    for (const Item &item : kItems) {
      const uint16_t handle = m_Handles[item.item];
      if (handle == 0) {
        continue;  // the model has no such characteristic
      }
      std::vector<uint8_t> value;
      if (readHandleAuto(handle, value)) {
        if (item.field == Wlan::Field::Frequency) {
          // D-058: the raw band value, to learn how a 5 GHz hotspot is reported (not secret).
          logHex(m_Link, TAG, value.data(), value.size());
        }
        Wlan::merge(current, item.field, value.data(), value.size());
      } else if (!m_Link.isConnected()) {
        return false;
      } else {
        logf(m_Link, Level::Warn, TAG, "WLAN param handle=0x%04X read failed: %s", handle,
             m_LastError.c_str());
      }
    }
    out = current;
    if (out.valid) {
      // Never log the passphrase itself (CLAUDE.md section 4).
      logf(m_Link, Level::Info, TAG,
           "WLAN credentials ssid='%s' passphrase_len=%u security=%d freq=%u channel=%u "
           "bssid=%s wait_ms=%lu",
           out.ssid.c_str(), static_cast<unsigned>(out.passphrase.size()), out.securityType,
           out.frequencyMhz, out.channel, out.bssid.empty() ? "-" : out.bssid.c_str(),
           static_cast<unsigned long>(m_Link.nowMs() - start));
      m_LastError.clear();
      return true;
    }
    m_Link.sleepMs(kCredentialPollMs);
  }
  m_LastError = out.ssid.empty()          ? "WLAN credentials missing SSID"
                : out.encryptedPassphrase ? "WLAN passphrase unreadable"
                                          : "WLAN credentials missing passphrase";
  return false;
}

}  // namespace SnapBadge
