/*
 * RicohGR2: see RicohGR2.h.
 */
#include "RicohGR2.h"

#include <esp_log.h>

#include <algorithm>

#include "CameraList.h"

namespace SnapBadge {

namespace {

constexpr const char *TAG = "RicohGR2";

void wipe(WlanCredentials &credentials) {
  std::fill(credentials.passphrase.begin(), credentials.passphrase.end(), '\0');
  credentials.passphrase.clear();
}

}  // namespace

RicohGR2::RicohGR2(const CameraRecord &record) : Camera(Type::RicohGr2, record) {}

const CameraDriver &RicohGR2::driver() {
  static const CameraDriver gr2 = [] {
    CameraDriver d;
    d.model = static_cast<uint32_t>(Type::RicohGr2);
    d.displayName = kDefaultName;
    d.create = [](const CameraRecord &record) -> std::unique_ptr<Camera> {
      return std::make_unique<RicohGR2>(record);
    };
    d.discover = [] { return std::vector<DiscoveredCamera>(); };  // added on a phone (4c)
    d.pair = &RicohGR2::pair;
    d.watchStart = [](const CameraRecord &) { return false; };  // no Bluetooth (D-104 D4)
    d.watchStop = [] {};
    d.watchRead = [](int &, uint32_t &) { return false; };
    d.confirmOnHotspot = [] {
      RicohGR2Selfie probe;
      if (!probe.checkCamera()) {
        ESP_LOGW(TAG, "setup check: %s", probe.lastError().c_str());
        return false;
      }
      return true;
    };
    return d;
  }();
  return gr2;
}

std::unique_ptr<Camera> RicohGR2::pair(const DiscoveredCamera &found) {
  CameraRecord record;
  record.type = static_cast<uint32_t>(Type::RicohGr2);
  record.name = found.name.empty() ? std::string(kDefaultName) : found.name;
  record.kind = IdentityKind::WifiBssid;
  record.address = found.address;
  auto camera = std::make_unique<RicohGR2>(record);
  if (!camera->connect(false)) {
    ESP_LOGW(TAG, "pair: %s", camera->lastError().c_str());
    return nullptr;
  }
  return camera;
}

bool RicohGR2::_connect(bool) {
  WlanCredentials credentials;
  const bool saved = CameraList::loadHotspot(m_Address, credentials);
  wipe(credentials);
  if (!saved) {
    m_LastError = "hotspot not saved";
    return false;
  }
  m_LastError.clear();
  linkUp();
  return true;
}

void RicohGR2::_disconnect() {
  if (Camera::isConnected()) {
    linkDown(0);
  }
}

WlanError RicohGR2::enable(WlanCredentials &out) {
  if (!CameraList::loadHotspot(m_Address, out)) {
    m_LastError = "hotspot not saved";
    return WlanError::CredentialsFailed;
  }
  return WlanError::None;
}

}  // namespace SnapBadge
