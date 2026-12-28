/*
 * RicohGR3: see RicohGR3.h. Security profile adapted from RicohGR4 (R-Core-2
 * Gr4LegacyPairingStrategy) with passkey entry instead of a fixed passkey.
 */
#include "RicohGR3.h"

#include <NimBLEDevice.h>
#include <esp_log.h>

#include "CameraList.h"
#include "portable/DriverStore.h"
#include "portable/PasskeyPrompt.h"

extern "C" {
#include "host/ble_hs.h"
}

namespace SnapBadge {

namespace {

constexpr const char *TAG = "RicohGR3";

// The handle cache in CameraList's driver data (NVS, D-106 G1).
class CameraListStore final: public DriverStore {
 public:
  bool load(uint64_t address, std::vector<uint8_t> &out) override {
    return CameraList::loadDriverData(address, out);
  }
  bool save(uint64_t address, const std::vector<uint8_t> &data) override {
    return CameraList::saveDriverData(address, data);
  }
  void erase(uint64_t address) override { CameraList::eraseDriverData(address); }
};

CameraListStore s_Store;

}  // namespace

RicohGR3::RicohGR3(const CameraRecord &record)
    : Ricoh(Type::RicohGr3, record, RicohHandles {}),
      m_Flow(session(), s_Store, PasskeyPrompt::shared(), record.address) {
  session().setHooks(&m_Flow);
}

void RicohGR3::applySecurity() {
  NimBLEDevice::setSecurityAuth(true, true, true);
  ble_hs_cfg.sm_keypress = 0;
  NimBLEDevice::setSecurityIOCap(BLE_HS_IO_KEYBOARD_ONLY);
  NimBLEDevice::setSecurityInitKey(BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID);
  NimBLEDevice::setSecurityRespKey(BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID);
  NimBLEDevice::setOwnAddrType(BLE_OWN_ADDR_RPA_PUBLIC_DEFAULT);
}

void RicohGR3::onPassKeyEntry(NimBLEConnInfo &connInfo) {
  if (PasskeyPrompt::shared().request(connInfo.getConnHandle())) {
    ESP_LOGI(TAG, "security: camera asks for its passkey");
  } else {
    // Not pairing (a reconnect whose bond the camera lost): the security wait times out.
    ESP_LOGW(TAG, "security: passkey request ignored, not pairing");
  }
}

const CameraDriver &RicohGR3::driver() {
  static const CameraDriver gr3 = [] {
    CameraDriver d;
    d.model = static_cast<uint32_t>(Type::RicohGr3);
    d.displayName = "GR III";
    d.create = [](const CameraRecord &record) -> std::unique_ptr<Camera> {
      return std::make_unique<RicohGR3>(record);
    };
    d.discover = [] { return Ricoh::discoverFamily(Type::RicohGr3, RicohAdvert::Family::Gr3); };
    d.pair = &RicohGR3::pair;
    d.watchStart = [](const CameraRecord &record) {
      return Ricoh::startRssiWatch(NimBLEAddress(record.address, record.addressType));
    };
    d.watchStop = &Ricoh::stopRssiWatch;
    d.watchRead = &Ricoh::watchedRssi;
    return d;
  }();
  return gr3;
}

std::unique_ptr<Camera> RicohGR3::pair(const DiscoveredCamera &found) {
  CameraRecord record;
  record.type = static_cast<uint32_t>(Type::RicohGr3);
  record.name = found.name.empty() ? std::string("GR III") : found.name;
  record.address = found.address;
  record.addressType = found.addressType;
  auto camera = std::make_unique<RicohGR3>(record);
  bool connected = false;
  {
    RicohGr3Flow::PromptScope prompt(PasskeyPrompt::shared());
    connected = camera->connect(true);
  }
  if (!connected) {
    if (camera->m_Flow.passkeyRefused()) {
      PasskeyPrompt::shared().noteRefused();
    }
    ESP_LOGW(TAG, "pairing %s failed: %s", record.name.c_str(), camera->lastError().c_str());
    return nullptr;
  }
  // D-106 G3: only a GR III is saved; D-087: it is named after its model.
  std::string model;
  if (!camera->m_Flow.confirmModel(model)) {
    return nullptr;
  }
  ESP_LOGI(TAG, "model \"%s\" names %s", model.c_str(), record.name.c_str());
  camera->setName(model);
  return camera;
}

}  // namespace SnapBadge
