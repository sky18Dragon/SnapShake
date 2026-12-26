/*
 * Ricoh: see Ricoh.h. Ported from furble (lib/furble/Ricoh.cpp, MIT) and
 * R-Core-2 (main/ricoh_ble_client.cpp: candidate scoring; the GATT request handling below).
 * The link, GATT and feature flows are in portable/RicohSession (D-128); this file is their
 * NimBLE / ESP-IDF transport, scanning and the pairing callbacks.
 */
#include "Ricoh.h"

#include <NimBLEDevice.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <algorithm>
#include <atomic>
#include <new>
#include <utility>

#include "portable/AsyncHandoff.h"
#include "portable/RicohGr4Protocol.h"

extern "C" {
#include "host/ble_gatt.h"
#include "host/ble_hs.h"
}

namespace SnapBadge {

// The portable flows name these NimBLE host codes by value.
static_assert(RicohLink::kReasonSupervisionTimeout == BLE_HS_HCI_ERR(BLE_ERR_CONN_SPVN_TMO));
static_assert(RicohLink::kAttInvalidHandle == BLE_HS_ATT_ERR(BLE_ATT_ERR_INVALID_HANDLE));
static_assert(RicohLink::kAttAttributeNotFound == BLE_HS_ATT_ERR(BLE_ATT_ERR_ATTR_NOT_FOUND));
static_assert(RicohLink::kAttAttributeNotLong == BLE_HS_ATT_ERR(BLE_ATT_ERR_ATTR_NOT_LONG));

namespace {

constexpr const char *TAG = "Ricoh";
constexpr uint16_t kScanIntervalMs = 100;
constexpr uint16_t kScanWindowMs = 100;
constexpr uint32_t kPollMs = 10;
// Our own disconnect: wait this long for the link to close before freeing the client.
constexpr uint32_t kDisconnectWaitMs = 500;

uint32_t millisNow() {
  return static_cast<uint32_t>(esp_timer_get_time() / 1000);
}

void sleepMs(uint32_t ms) {
  vTaskDelay(pdMS_TO_TICKS(ms));
}

// Async GATT operation context. If the caller times out the context is
// abandoned and freed by the late callback instead (R-Core-2 pattern); the
// AsyncHandoff decides who frees it (code review H-2).
struct GattContext {
  AsyncHandoff handoff;
  int status = BLE_HS_EUNKNOWN;  // written before handoff.complete()
  bool longRead = false;
  std::vector<uint8_t> value;
};

void finish(GattContext *ctx, int status) {
  ctx->status = status;
  if (ctx->handoff.complete()) {
    delete ctx;  // the caller gave up: this callback owns the context
  }
}

int onWrite(uint16_t, const ble_gatt_error *error, ble_gatt_attr *, void *arg) {
  finish(static_cast<GattContext *>(arg), error != nullptr ? error->status : BLE_HS_EUNKNOWN);
  return 0;
}

int onRead(uint16_t, const ble_gatt_error *error, ble_gatt_attr *attr, void *arg) {
  auto *ctx = static_cast<GattContext *>(arg);
  const int status = error != nullptr ? error->status : BLE_HS_EUNKNOWN;
  if (status == 0 && attr != nullptr && attr->om != nullptr) {
    const uint16_t len = OS_MBUF_PKTLEN(attr->om);
    const size_t old = ctx->value.size();
    ctx->value.resize(old + len);
    if (len > 0) {
      os_mbuf_copydata(attr->om, 0, len, ctx->value.data() + old);
    }
    if (!ctx->longRead) {
      finish(ctx, 0);
    }
    return 0;
  }
  finish(ctx, status);
  return 0;
}

// True: the result is in `ctx` and the caller frees it. False: timed out, the late
// callback frees `ctx`; the caller must not touch it again.
bool waitDone(GattContext *ctx, uint32_t timeoutMs) {
  const uint32_t start = millisNow();
  while (!ctx->handoff.done()) {
    if ((millisNow() - start) >= timeoutMs) {
      return ctx->handoff.abandon();
    }
    sleepMs(kPollMs);
  }
  return true;
}

bool advertises(const NimBLEAdvertisedDevice *d, const char *uuid) {
  return d->isAdvertisingService(NimBLEUUID(uuid));
}

int candidateScore(const NimBLEAdvertisedDevice *d) {
  int score = d->isConnectable() ? 2000 : 0;
  if (advertises(d, RicohGr4::kShootingServiceUuid)) {
    score += 300;
  }
  if (advertises(d, RicohGr4::kCameraServiceUuid)) {
    score += 250;
  }
  if (advertises(d, RicohGr4::kInfoServiceUuid)) {
    score += 200;
  }
  if (advertises(d, RicohGr4::kControlServiceUuid)) {
    score += 150;
  }
  if (d->haveName() && RicohGr4::nameLooksLikeRicoh(d->getName().c_str())) {
    score += 50;
  }
  return score + d->getRSSI();
}

// The model code in RICOH's manufacturer data (scan response, D-106 G3); kNoModelCode if none.
uint8_t advertisedModelCode(const NimBLEAdvertisedDevice *d) {
  for (uint8_t i = 0; i < d->getManufacturerDataCount(); ++i) {
    const std::string data = d->getManufacturerData(i);
    const uint8_t code =
        RicohAdvert::modelCode(reinterpret_cast<const uint8_t *>(data.data()), data.size());
    if (code != RicohAdvert::kNoModelCode) {
      return code;
    }
  }
  return RicohAdvert::kNoModelCode;
}

}  // namespace

bool Ricoh::matches(const NimBLEAdvertisedDevice *d) {
  return advertises(d, RicohGr4::kInfoServiceUuid) || advertises(d, RicohGr4::kCameraServiceUuid)
         || advertises(d, RicohGr4::kShootingServiceUuid)
         || advertises(d, RicohGr4::kControlServiceUuid)
         || (d->haveName() && RicohGr4::nameLooksLikeRicoh(d->getName().c_str()));
}

std::vector<RicohScanResult> Ricoh::scanAll(uint32_t durationMs) {
  NimBLEScan *scanner = NimBLEDevice::getScan();
  scanner->setActiveScan(true);
  scanner->setInterval(kScanIntervalMs);
  scanner->setWindow(kScanWindowMs);
  ESP_LOGI(TAG, "scan start %lums", static_cast<unsigned long>(durationMs));
  NimBLEScanResults results = scanner->getResults(durationMs, false);

  std::vector<std::pair<int, RicohScanResult>> scored;
  for (const NimBLEAdvertisedDevice *d : results) {
    if (d == nullptr || !matches(d)) {
      continue;
    }
    const int score = candidateScore(d);
    RicohScanResult candidate;
    candidate.found = true;
    candidate.address = d->getAddress();
    candidate.name = d->haveName() ? d->getName() : std::string();
    candidate.rssi = d->getRSSI();
    candidate.modelCode = advertisedModelCode(d);
    ESP_LOGI(TAG, "candidate addr=%s type=%u name='%s' rssi=%d connectable=%d model=%u score=%d",
             d->getAddress().toString().c_str(), d->getAddressType(), candidate.name.c_str(),
             candidate.rssi, d->isConnectable(), candidate.modelCode, score);
    scored.emplace_back(score, candidate);
  }
  scanner->clearResults();
  std::stable_sort(scored.begin(), scored.end(),
                   [](const auto &a, const auto &b) { return a.first > b.first; });
  std::vector<RicohScanResult> found;
  for (auto &entry : scored) {
    found.push_back(entry.second);
  }
  return found;
}

DiscoveredCamera Ricoh::discovered(const RicohScanResult &found, Type model) {
  DiscoveredCamera camera;
  camera.model = static_cast<uint32_t>(model);
  camera.name = found.name;
  camera.address = static_cast<uint64_t>(found.address);
  camera.addressType = found.address.getType();
  camera.rssi = found.rssi;
  return camera;
}

std::vector<DiscoveredCamera> Ricoh::discoverFamily(Type model, RicohAdvert::Family family) {
  std::vector<DiscoveredCamera> found;
  for (const RicohScanResult &candidate : scanAll()) {
    if (RicohAdvert::listedFor(family, candidate.modelCode)) {
      found.push_back(discovered(candidate, model));
    }
  }
  return found;
}

RicohScanResult Ricoh::scan(uint32_t durationMs) {
  const std::vector<RicohScanResult> found = scanAll(durationMs);
  return found.empty() ? RicohScanResult {} : found.front();
}

namespace {

// Finder watch: the NimBLE host task reports every advertisement (duplicates
// included, nothing stored); the watched camera's RSSI and time are kept.
class RssiWatch: public NimBLEScanCallbacks {
 public:
  NimBLEAddress m_Address;
  std::atomic<int> m_Rssi {0};
  std::atomic<uint32_t> m_HeardAtMs {0};
  std::atomic<bool> m_Heard {false};
  bool m_Running = false;

  void onResult(const NimBLEAdvertisedDevice *device) override {
    if (device->getAddress() == m_Address) {
      m_Rssi = device->getRSSI();
      m_HeardAtMs = static_cast<uint32_t>(esp_timer_get_time() / 1000);
      m_Heard = true;
    }
  }
};

RssiWatch s_Watch;

}  // namespace

bool Ricoh::startRssiWatch(const NimBLEAddress &address) {
  NimBLEScan *scanner = NimBLEDevice::getScan();
  if (s_Watch.m_Running) {
    if (s_Watch.m_Address == address) {
      return true;
    }
    stopRssiWatch();
  }
  s_Watch.m_Address = address;
  s_Watch.m_Heard = false;
  scanner->setScanCallbacks(&s_Watch, true);  // every advertisement, not only the first
  scanner->setMaxResults(0);                  // report only, keep nothing
  scanner->setActiveScan(false);              // passive: never send scan requests
  scanner->setInterval(kScanIntervalMs);
  scanner->setWindow(kScanWindowMs);
  if (!scanner->start(0, false, true)) {  // 0 = until stopped
    ESP_LOGE(TAG, "RSSI watch: scan start failed");
    scanner->setScanCallbacks(nullptr);
    scanner->setMaxResults(0xFF);
    return false;
  }
  s_Watch.m_Running = true;
  ESP_LOGI(TAG, "RSSI watch start %s", address.toString().c_str());
  return true;
}

void Ricoh::stopRssiWatch() {
  if (!s_Watch.m_Running) {
    return;
  }
  NimBLEScan *scanner = NimBLEDevice::getScan();
  scanner->stop();
  scanner->setScanCallbacks(nullptr);  // back to the defaults scanAll() uses
  scanner->setMaxResults(0xFF);
  scanner->clearResults();
  s_Watch.m_Running = false;
  ESP_LOGI(TAG, "RSSI watch stop");
}

bool Ricoh::rssiWatchRunning() {
  return s_Watch.m_Running;
}

void Ricoh::logAdvertising(const NimBLEAddress &address, uint32_t durationMs) {
  if (s_Watch.m_Running) {
    ESP_LOGW(TAG, "CONNECT-PROBE skipped: RSSI watch running");
    return;
  }
  NimBLEScan *scanner = NimBLEDevice::getScan();
  scanner->setActiveScan(false);  // passive: only what the camera sends on its own
  scanner->setInterval(kScanIntervalMs);
  scanner->setWindow(kScanWindowMs);
  NimBLEScanResults results = scanner->getResults(durationMs, false);
  const NimBLEAdvertisedDevice *d = results.getDevice(address);
  if (d != nullptr) {
    ESP_LOGW(TAG, "CONNECT-PROBE %s advertising rssi=%d connectable=%d (%d devices in %lu ms)",
             address.toString().c_str(), d->getRSSI(), d->isConnectable(), results.getCount(),
             static_cast<unsigned long>(durationMs));
  } else {
    ESP_LOGW(TAG, "CONNECT-PROBE %s not advertising (%d other devices in %lu ms)",
             address.toString().c_str(), results.getCount(),
             static_cast<unsigned long>(durationMs));
  }
  scanner->clearResults();
}

bool Ricoh::watchedRssi(int &rssi, uint32_t &heardAtMs) {
  if (!s_Watch.m_Heard) {
    return false;
  }
  rssi = s_Watch.m_Rssi;
  heardAtMs = s_Watch.m_HeardAtMs;
  return true;
}

uint32_t Ricoh::onPassKeyDisplay(NimBLEConnInfo &) {
  return passkey();
}

void Ricoh::onConfirmPasskey(NimBLEConnInfo &connInfo, uint32_t) {
  ESP_LOGI(TAG, "security: confirming numeric comparison");
  NimBLEDevice::injectConfirmPasskey(connInfo, true);
}

void Ricoh::onAuthenticationComplete(NimBLEConnInfo &connInfo) {
  ESP_LOGI(TAG, "security: complete bonded=%d encrypted=%d authenticated=%d key_size=%u",
           connInfo.isBonded(), connInfo.isEncrypted(), connInfo.isAuthenticated(),
           static_cast<unsigned>(connInfo.getSecKeySize()));
}

bool Ricoh::_connect(bool pairNew) {
  applySecurity();
  return m_Session.connect(pairNew, m_Name);
}

void Ricoh::_disconnect() {
  if (m_Client == nullptr) {
    return;
  }
  if (m_Client->isConnected()) {
    m_Client->disconnect();
    // NimBLE frees the client only once the disconnect event arrives (isConnected() is
    // already false while disconnecting; the handle is cleared by the event). A connect
    // right after (D-084 closes a powered-off camera's link) would find no free client.
    const uint32_t start = millisNow();
    while (m_Client->getConnHandle() != BLE_HS_CONN_HANDLE_NONE
           && (millisNow() - start) < kDisconnectWaitMs) {
      sleepMs(kPollMs);
    }
  }
  m_Client->setClientCallbacks(nullptr, false);
  NimBLEDevice::deleteClient(m_Client);
  m_Client = nullptr;
}

bool Ricoh::connectionRssi(int &rssi) {
  if (!isConnected()) {
    m_LastError = "BLE not connected";
    return false;
  }
  rssi = m_Client->getRssi();
  // NimBLE returns 0 when the controller cannot report RSSI.
  return rssi != 0;
}

bool Ricoh::readConnParams(ConnParams &out) {
  if (!isConnected()) {
    m_LastError = "BLE not connected";
    return false;
  }
  const NimBLEConnInfo info = m_Client->getConnInfo();
  out.minInterval = info.getConnInterval();
  out.maxInterval = info.getConnInterval();
  out.latency = info.getConnLatency();
  out.timeout = info.getConnTimeout();
  return true;
}

bool Ricoh::requestConnParams(const ConnParams &params) {
  if (!isConnected()) {
    m_LastError = "BLE not connected";
    return false;
  }
  if (!m_Client->updateConnParams(params.minInterval, params.maxInterval, params.latency,
                                  params.timeout)) {
    m_LastError = "conn param update failed err=" + std::to_string(m_Client->getLastError());
    return false;
  }
  return true;
}

// --- BleLink: RicohLink on NimBLE (D-128) ---

uint32_t Ricoh::BleLink::nowMs() {
  return millisNow();
}

void Ricoh::BleLink::sleepMs(uint32_t ms) {
  SnapBadge::sleepMs(ms);
}

void Ricoh::BleLink::log(Level level, const char *tag, const char *text) {
  switch (level) {
    case Level::Error:
      ESP_LOGE(tag, "%s", text);
      break;
    case Level::Warn:
      ESP_LOGW(tag, "%s", text);
      break;
    case Level::Info:
      ESP_LOGI(tag, "%s", text);
      break;
  }
}

std::string Ricoh::BleLink::peerText() {
  return m_Camera.bleAddress().toString();
}

bool Ricoh::BleLink::isBonded() {
  return NimBLEDevice::isBonded(m_Camera.bleAddress());
}

bool Ricoh::BleLink::deleteBond() {
  return NimBLEDevice::deleteBond(m_Camera.bleAddress());
}

bool Ricoh::BleLink::connect(uint32_t timeoutMs, std::string &error) {
  NimBLEClient *client = NimBLEDevice::createClient();
  if (client == nullptr) {
    error = "NimBLE create client failed";
    return false;
  }
  m_Camera.m_Client = client;
  client->setClientCallbacks(&m_Camera, false);
  client->setConnectTimeout(timeoutMs);
  const NimBLEAddress peer = m_Camera.bleAddress();
  if (!client->connect(peer, true, false, true)) {
    const int err = client->getLastError();
    error = "connect failed err=" + std::to_string(err);
    // PJ6: nothing answered the direct connect; log whether the camera advertises at all.
    if (err == BLE_HS_ETIMEOUT) {
      logAdvertising(peer);
    }
    return false;
  }
  return true;
}

bool Ricoh::BleLink::startSecurity(std::string &error) {
  NimBLEClient *client = m_Camera.m_Client;
  if (client == nullptr) {
    error = "BLE not connected";
    return false;
  }
  if (!client->getConnInfo().isEncrypted() && !client->secureConnection(true)) {
    const int err = client->getLastError();
    if (err != BLE_HS_EALREADY) {
      error = "security start failed err=" + std::to_string(err);
      return false;
    }
  }
  return true;
}

RicohLink::Security Ricoh::BleLink::security() {
  Security out;
  NimBLEClient *client = m_Camera.m_Client;
  if (client == nullptr || !client->isConnected()) {
    return out;
  }
  const NimBLEConnInfo info = client->getConnInfo();
  out.encrypted = info.isEncrypted();
  out.bonded = info.isBonded();
  out.authenticated = info.isAuthenticated();
  return out;
}

RicohLink::GattResult Ricoh::BleLink::read(uint16_t handle,
                                           bool longRead,
                                           std::vector<uint8_t> &value,
                                           uint32_t timeoutMs) {
  auto *ctx = new (std::nothrow) GattContext();
  if (ctx == nullptr) {
    return {GattResult::Kind::StartFailed, BLE_HS_ENOMEM};
  }
  ctx->longRead = longRead;
  const uint16_t conn = m_Camera.m_Client->getConnHandle();
  const int rc = longRead ? ble_gattc_read_long(conn, handle, 0, onRead, ctx)
                          : ble_gattc_read(conn, handle, onRead, ctx);
  if (rc != 0) {
    delete ctx;
    return {GattResult::Kind::StartFailed, rc};
  }
  if (!waitDone(ctx, timeoutMs)) {
    return {GattResult::Kind::Timeout, 0};  // ctx now belongs to the late callback
  }
  const int status = ctx->status;
  if (status == 0 || status == BLE_HS_EDONE) {
    value = std::move(ctx->value);
    delete ctx;
    return {GattResult::Kind::Ok, 0};
  }
  delete ctx;
  return {GattResult::Kind::Failed, status};
}

RicohLink::GattResult Ricoh::BleLink::write(uint16_t handle,
                                            const uint8_t *data,
                                            size_t length,
                                            uint32_t timeoutMs) {
  auto *ctx = new (std::nothrow) GattContext();
  if (ctx == nullptr) {
    return {GattResult::Kind::StartFailed, BLE_HS_ENOMEM};
  }
  const int rc = ble_gattc_write_flat(m_Camera.m_Client->getConnHandle(), handle, data,
                                      static_cast<uint16_t>(length), onWrite, ctx);
  if (rc != 0) {
    delete ctx;
    return {GattResult::Kind::StartFailed, rc};
  }
  if (!waitDone(ctx, timeoutMs)) {
    return {GattResult::Kind::Timeout, 0};  // ctx now belongs to the late callback
  }
  const int status = ctx->status;
  delete ctx;
  return status == 0 ? GattResult {GattResult::Kind::Ok, 0}
                     : GattResult {GattResult::Kind::Failed, status};
}

bool Ricoh::BleLink::discover(const std::string &uuid,
                              std::vector<RicohGr3::DiscoveredCharacteristic> &out) {
  NimBLEClient *client = m_Camera.m_Client;
  if (client == nullptr || !client->isConnected()) {
    return false;
  }
  NimBLERemoteService *service = client->getService(NimBLEUUID(uuid));
  if (service == nullptr) {
    return false;
  }
  for (NimBLERemoteCharacteristic *c : service->getCharacteristics(true)) {
    out.push_back({service->getUUID().toString(), c->getUUID().toString(), c->getHandle()});
  }
  return true;
}

bool Ricoh::BleLink::subscribe(const char *serviceUuid,
                               const char *characteristicUuid,
                               Notify notify,
                               uint16_t &handle,
                               std::string &error) {
  NimBLEClient *client = m_Camera.m_Client;
  NimBLERemoteService *service = client != nullptr ? client->getService(serviceUuid) : nullptr;
  NimBLERemoteCharacteristic *c =
      service != nullptr ? service->getCharacteristic(characteristicUuid) : nullptr;
  if (c == nullptr || !c->canNotify()) {
    error = "characteristic unavailable";
    return false;
  }
  const bool ok = c->subscribe(true, [notify](NimBLERemoteCharacteristic *, uint8_t *data,
                                              size_t length, bool) { notify(data, length); });
  if (!ok) {
    error = "subscribe failed";
    return false;
  }
  handle = c->getHandle();
  return true;
}

bool Ricoh::BleLink::injectPasskey(uint16_t connection, uint32_t passkey, std::string &error) {
  NimBLEClient *client = m_Camera.m_Client;
  if (client == nullptr || connection != client->getConnHandle()) {
    error = "passkey for another link";
    return false;
  }
  if (!NimBLEDevice::injectPassKey(client->getConnInfo(), passkey)) {
    error = "passkey inject failed";
    return false;
  }
  return true;
}

}  // namespace SnapBadge
