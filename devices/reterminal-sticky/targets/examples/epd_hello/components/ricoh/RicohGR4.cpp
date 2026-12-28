/*
 * RicohGR4: see RicohGR4.h for provenance (R-Core-2; split out of the M1 RicohBleClient).
 */
#include "RicohGR4.h"

#include <NimBLEDevice.h>
#include <esp_log.h>

extern "C" {
#include "host/ble_hs.h"
}

namespace SnapBadge {

namespace {

constexpr const char *TAG = "RicohGR4";

}  // namespace

RicohGR4::RicohGR4(const CameraRecord &record)
    : Ricoh(Type::RicohGr4, record, RicohGr4::handleTable()) {}

// R-Core-2 Gr4LegacyPairingStrategy::apply.
void RicohGR4::applySecurity() {
  NimBLEDevice::setSecurityAuth(true, true, true);
  ble_hs_cfg.sm_keypress = 0;
  NimBLEDevice::setSecurityIOCap(BLE_HS_IO_DISPLAY_YESNO);
  NimBLEDevice::setSecurityInitKey(BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID);
  NimBLEDevice::setSecurityRespKey(BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID);
  NimBLEDevice::setSecurityPasskey(RicohGr4::kPasskey);
  NimBLEDevice::setOwnAddrType(BLE_OWN_ADDR_RPA_PUBLIC_DEFAULT);
}

const CameraDriver &RicohGR4::driver() {
  static const CameraDriver gr4 = [] {
    CameraDriver d;
    d.model = static_cast<uint32_t>(Type::RicohGr4);
    d.displayName = "GR";
    d.create = [](const CameraRecord &record) -> std::unique_ptr<Camera> {
      return std::make_unique<RicohGR4>(record);
    };
    d.discover = [] { return Ricoh::discoverFamily(Type::RicohGr4, RicohAdvert::Family::Gr4); };
    d.pair = &RicohGR4::pair;
    d.watchStart = [](const CameraRecord &record) {
      return Ricoh::startRssiWatch(NimBLEAddress(record.address, record.addressType));
    };
    d.watchStop = &Ricoh::stopRssiWatch;
    d.watchRead = &Ricoh::watchedRssi;
    return d;
  }();
  return gr4;
}

std::unique_ptr<Camera> RicohGR4::pairNearest() {
  const RicohScanResult found = Ricoh::scan();
  if (!found.found) {
    ESP_LOGW(TAG, "no RICOH camera found");
    return nullptr;
  }
  return pair(discovered(found, Type::RicohGr4));
}

std::unique_ptr<Camera> RicohGR4::pair(const DiscoveredCamera &found) {
  CameraRecord record;
  record.type = static_cast<uint32_t>(Type::RicohGr4);
  record.name = found.name.empty() ? std::string("GR IV") : found.name;
  record.address = found.address;
  record.addressType = found.addressType;
  auto camera = std::make_unique<RicohGR4>(record);
  if (!camera->connect(true)) {
    ESP_LOGW(TAG, "pairing %s failed: %s", record.name.c_str(), camera->lastError().c_str());
    return nullptr;
  }
  // D-087: a new camera is named after its model ("GR IV"); the list numbers repeats.
  // Without a readable model it keeps its Bluetooth name.
  std::string model;
  if (camera->session().readModelName(model)) {
    ESP_LOGI(TAG, "model \"%s\" names %s", model.c_str(), record.name.c_str());
    camera->setName(model);
  } else {
    ESP_LOGW(TAG, "model name unread (%s), keeping %s", camera->lastError().c_str(),
             record.name.c_str());
  }
  return camera;
}

}  // namespace SnapBadge
