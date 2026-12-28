#include "camera_link.h"

#include "photo_info.h"
#include <CameraList.h>
#include <GrHttp.h>
#include <NimBLEDevice.h>
#include <RicohGR4.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <portable/CameraRegistry.h>
#include <portable/GrApiParse.h>

#include <algorithm>
#include <cstring>

#include "hotspot.h"
#include "recovery.h"
#include "newest_photo.h"
#include "photo_list.h"

using SnapBadge::Camera;
using SnapBadge::CameraList;
using SnapBadge::RicohGR4;

namespace {

constexpr const char *TAG = "camera_link";
constexpr const char *kBleName = "SnapShake";
constexpr size_t kPreviewMaxBytes = CAMERA_PREVIEW_MAX;  // about 56 KB is usual
constexpr size_t kListMaxBytes = 1024 * 1024;    // 32 bytes per photo
constexpr int kDownloadTries = 3;
constexpr uint32_t kFetchLimitMs = 30000;  // the slowest card write took 14 s
constexpr uint32_t kJoinLimitMs = 15000;

uint8_t *s_jpeg;

uint32_t nowMs() {
  return static_cast<uint32_t>(esp_timer_get_time() / 1000);
}

void sleepMs(uint32_t ms) {
  vTaskDelay(pdMS_TO_TICKS(ms));
}

// Reading pairing state for the guide must not power the radio.
void loadRecords() {
  static bool s_loaded = false;
  if (!s_loaded) {
    SnapBadge::CameraRegistry::add(RicohGR4::driver());
    CameraList::load();
    s_loaded = true;
  }
}

bool begin() {
  loadRecords();
  return SnapBadge::BleCamera::initBle(kBleName);
}

Camera *savedCamera() {
  const int index = CameraList::current();
  return index < 0 ? nullptr : CameraList::get(static_cast<size_t>(index));
}

camera_link_result_t connect(Camera &camera) {
  if (camera.isConnected()) {
    return CAMERA_LINK_OK;
  }
  // A link the camera dropped still holds the only NimBLE client: release it,
  // or connecting fails at once without looking for the camera.
  camera.disconnect();
  if (camera.connect(false)) {
    return CAMERA_LINK_OK;
  }
  ESP_LOGW(TAG, "connect: %s", camera.lastError().c_str());
  if (camera.lastConnectFailure() == Camera::ConnectFailure::BondRejected) return CAMERA_LINK_BOND_REJECTED;
  return camera.lastConnectFailure() == Camera::ConnectFailure::PoweredOff ? CAMERA_LINK_OFF
                                                                           : CAMERA_LINK_NOT_FOUND;
}

// Time budget of one fetch. A radio or HTTP request under way is not cut
// short, so a fetch can run over by the timeout of one request.
class Deadline {
 public:
  uint32_t left() const {
    const uint32_t used = nowMs() - m_Start;
    return used < kFetchLimitMs ? kFetchLimitMs - used : 0;
  }

 private:
  uint32_t m_Start = nowMs();
};

bool scanSaved(const NimBLEAddress &peer, uint32_t duration) {
  auto *scanner = NimBLEDevice::getScan();
  scanner->setActiveScan(false);
  scanner->setInterval(100);
  scanner->setWindow(100);
  const auto results = scanner->getResults(duration, false);
  const auto *device = results.getDevice(peer);
  const bool match = device && device->getAddressType() == peer.getType() && device->isConnectable();
  scanner->clearResults();
  if (match) ESP_LOGI(TAG, "saved camera advertising, retrying once");
  return match;
}

// Even a failed enable may have switched the camera on. Never skip
// cleanup on cancellation or when the download budget is exhausted.
class HotspotGuard {
 public:
  HotspotGuard(RicohGR4 &camera, bool &closed) : m_Camera(camera), m_Closed(closed) {}
  HotspotGuard(const HotspotGuard &) = delete;
  HotspotGuard &operator=(const HotspotGuard &) = delete;

  ~HotspotGuard() {
    snapshake::hotspot::leave();
    m_Closed = snapshake::closeHotspot(
        [&] { return connect(m_Camera) == CAMERA_LINK_OK && m_Camera.wlan()->disable(); },
        [&] {
          uint8_t value;
          return m_Camera.session().readWlanSwitch(value) && value == SnapBadge::RicohGr4::kWlanOff;
        },
        [&] { m_Camera.disconnect(); }, sleepMs);
    if (m_Closed) ESP_LOGI(TAG, "camera hotspot off (read back)");
    else ESP_LOGE(TAG, "camera hotspot off unconfirmed");
  }

 private:
  RicohGR4 &m_Camera;
  bool &m_Closed;
};

// The library logs the hotspot name at info level: silence it for this call.
bool openHotspot(Camera &camera, SnapBadge::WlanCredentials &credentials) {
  constexpr const char *kLibraryTag = "Ricoh";
  const esp_log_level_t level = esp_log_level_get(kLibraryTag);
  esp_log_level_set(kLibraryTag, ESP_LOG_WARN);
  const SnapBadge::WlanError error = camera.wlan()->enable(credentials);
  esp_log_level_set(kLibraryTag, level);
  return error == SnapBadge::WlanError::None;
}

bool readNewest(SnapBadge::CameraPhoto &out) {
  SnapBadge::GrHttp http;
  std::string body;
  int status = 0;
  if (!http.request("GET", "/v1/photos", "", SnapBadge::GrTransport::kCommandTimeoutMs, status, &body,
                    kListMaxBytes)) {
    ESP_LOGW(TAG, "photo list: %s", http.lastError().c_str());
    return false;
  }
  if (status != 200) return false;
  bool empty = false;
  out = {};
  return snapshake::newestInList(body, out, &empty) || empty;
}

// Optional per-photo fields. Keep the preview if metadata is unavailable.
void readPhotoInfo(const std::string &name, snap_metadata_t &meta, snapshake::Position &position) {
  SnapBadge::GrHttp http;
  std::string body;
  int status = 0;
  meta = {};
  meta.orientation = 1;
  position = {};
  const std::string path = "/v1/photos/" + SnapBadge::GrApi::encodePath(name) + "/info";
  if (http.request("GET", path, "", SnapBadge::GrTransport::kCommandTimeoutMs, status, &body,
                   SnapBadge::GrTransport::kCommandBodyMaxBytes) && status == 200) {
    snapshake::parsePhotoInfo(body, meta, position);
  } else {
    ESP_LOGW(TAG, "photo metadata unavailable");
  }
}

camera_link_result_t download(Camera &camera, const std::string &known, const Deadline &deadline,
                              camera_link_photo_t *out, snapshake::Position &position,
                              camera_progress_fn progress, camera_cancel_fn cancelled, bool retryKnown) {
  SnapBadge::ISelfieApi &api = *camera.selfieApi();
  SnapBadge::CameraPhoto photo;
  const uint32_t start = nowMs();
  const snapshake::Newest newest = snapshake::waitForNewest(
      readNewest, known, deadline.left(), nowMs, sleepMs, photo,
      [progress] { progress(CAMERA_PROGRESS_WAIT); }, cancelled);
  ESP_LOGI(TAG, "photo list %lu ms", static_cast<unsigned long>(nowMs() - start));
  switch (newest) {
    case snapshake::Newest::Cancelled:
      return CAMERA_LINK_CANCELLED;
    case snapshake::Newest::Unchanged:
      if (!retryKnown) return CAMERA_LINK_NO_NEW;
      break;
    case snapshake::Newest::NoJpeg:
      return CAMERA_LINK_NO_JPEG;
    case snapshake::Newest::Failed:
      return CAMERA_LINK_FAILED;
    case snapshake::Newest::Found:
      break;
  }
  if (!deadline.left()) return CAMERA_LINK_FAILED;
  progress(CAMERA_PROGRESS_DOWNLOAD);
  const std::string name = snapshake::photoName(photo);
  if (name.size() >= sizeof(out->name)) {
    ESP_LOGE(TAG, "photo name too long");
    return CAMERA_LINK_FAILED;
  }
  for (int i = 0; i < kDownloadTries && deadline.left() > 0; i++) {
    if (cancelled()) return CAMERA_LINK_CANCELLED;
    if (i > 0) {
      if (deadline.left() <= snapshake::kRetryMs) break;
      sleepMs(snapshake::kRetryMs);
      if (cancelled()) return CAMERA_LINK_CANCELLED;
      if (!deadline.left()) break;
    }
    if (api.downloadPreview(photo, s_jpeg, kPreviewMaxBytes, out->length)) {
      std::memcpy(out->name, name.c_str(), name.size() + 1);
      out->jpeg = s_jpeg;
      if (cancelled()) return CAMERA_LINK_CANCELLED;
      if (deadline.left()) readPhotoInfo(name, out->metadata, position);
      return CAMERA_LINK_OK;
    }
    ESP_LOGW(TAG, "download: %s", api.lastError().c_str());
  }
  return CAMERA_LINK_FAILED;
}

}  // namespace

const char *camera_link_result_name(camera_link_result_t result) {
  static const char *const NAMES[] = {"ok", "no new photo", "not paired", "camera not found", "camera off", "failed",
                                      "no JPEG", "bond rejected", "cancelled", "pair timeout", "save failed",
                                      "hotspot off unconfirmed"};
  return NAMES[result];
}

bool camera_link_paired(void) {
  loadRecords();
  return savedCamera() != nullptr;
}

camera_link_result_t camera_link_pair(camera_progress_fn progress, camera_cancel_fn cancelled) {
  if (!begin()) return CAMERA_LINK_FAILED;
  Camera *old = savedCamera();
  if (old) old->disconnect();
  const auto &driver = RicohGR4::driver();
  const auto found = driver.discover();
  if (cancelled()) return CAMERA_LINK_CANCELLED;
  if (found.empty()) return CAMERA_LINK_NOT_FOUND;
  // Prefer a different camera when the previous one is still advertising.
  const auto other = std::find_if(found.begin(), found.end(), [old](const auto &item) {
    return !old || item.address != old->address();
  });
  const auto &target = other == found.end() ? found.front() : *other;
  const NimBLEAddress address(target.address, target.addressType);
  const bool bonded = NimBLEDevice::isBonded(address);
  // pair(true) deletes a pre-existing bond. Never do that to a working
  // current camera merely because a replacement was out of range.
  if (old && old->address() == target.address && bonded) {
    const auto probe = connect(*old);
    old->disconnect();
    if (cancelled()) return CAMERA_LINK_CANCELLED;
    if (probe != CAMERA_LINK_BOND_REJECTED) return CAMERA_LINK_NOT_FOUND;
  }
  if ((!bonded && NimBLEDevice::getNumBonds() >= CONFIG_BT_NIMBLE_MAX_BONDS) ||
      (CameraList::find(target.address) < 0 && CameraList::size() >= SnapBadge::CameraRecords::kMaxCameras)) {
    return CAMERA_LINK_SAVE_FAILED;
  }
  progress(CAMERA_PROGRESS_CONFIRM);
  if (cancelled()) return CAMERA_LINK_CANCELLED;
  // Use the same GR IV constructor as driver.pair, retaining the error for
  // the timeout prompt instead of losing it when the factory returns null.
  SnapBadge::CameraRecord record;
  record.type = target.model;
  record.address = target.address;
  record.addressType = target.addressType;
  record.name = "GR IV";
  auto camera = driver.create(record);
  if (!camera) return CAMERA_LINK_FAILED;
  const bool connected = camera->connect(true);
  const bool cancel = cancelled();
  if (!connected || cancel) {
    const bool timeout = camera->lastError() == "BLE security timeout";
    camera->disconnect();
    if (!bonded && NimBLEDevice::isBonded(address)) NimBLEDevice::deleteBond(address);
    if (cancel) return CAMERA_LINK_CANCELLED;
    return timeout ? CAMERA_LINK_PAIR_TIMEOUT : CAMERA_LINK_FAILED;
  }
  const int previous = CameraList::current();
  const int index = CameraList::add(std::move(camera));
  const bool interrupted = cancelled();
  if (interrupted || index < 0 || !CameraList::select(static_cast<size_t>(index))) {
    // add/select can update RAM before a failed NVS commit.
    const int candidate = CameraList::find(target.address);
    if (candidate >= 0 && CameraList::get(candidate)) CameraList::get(candidate)->disconnect();
    // A failed select may have changed the RAM selection. Do not persist
    // that selection while deleting a cancelled candidate.
    if (candidate >= 0 && candidate != previous && !bonded) {
      if (previous >= 0 && CameraList::current() != previous) CameraList::select(previous);
      CameraList::remove(candidate);
    }
    CameraList::load();
    return interrupted ? CAMERA_LINK_CANCELLED : CAMERA_LINK_SAVE_FAILED;
  }
  // Single-camera product: retire the previous entry only after select
  // committed, so switching cameras repeatedly cannot fill the four slots.
  if (previous >= 0 && previous != index && !CameraList::remove(previous)) {
    ESP_LOGW(TAG, "old record cleanup failed");
  }
  return CAMERA_LINK_OK;
}

camera_link_result_t camera_link_fetch(const char *known, camera_link_photo_t *out,
                                       camera_progress_fn progress, camera_cancel_fn cancelled,
                                       bool retryKnown) {
  *out = {};
  out->metadata.orientation = 1;
  if (cancelled()) return CAMERA_LINK_CANCELLED;
  if (s_jpeg == nullptr) {
    s_jpeg = static_cast<uint8_t *>(heap_caps_malloc(kPreviewMaxBytes, MALLOC_CAP_SPIRAM));
  }
  if (s_jpeg == nullptr || !begin()) {
    return CAMERA_LINK_FAILED;
  }
  Camera *camera = savedCamera();
  if (camera == nullptr) {
    return CAMERA_LINK_NOT_PAIRED;
  }
  if (camera->type() != Camera::Type::RicohGr4) return CAMERA_LINK_FAILED;
  const NimBLEAddress peer(camera->address(), camera->addressType());
  if (!NimBLEDevice::isBonded(peer)) {
    return CAMERA_LINK_BOND_REJECTED;
  }
  const Deadline deadline;
  const uint32_t start = nowMs();
  const auto connection = snapshake::reconnect(
      [&] { return NimBLEDevice::isBonded(peer) ? connect(*camera) : CAMERA_LINK_BOND_REJECTED; },
      [&](uint32_t duration) { return scanSaved(peer, duration); },
      [&] { return deadline.left(); }, cancelled);
  if (connection != CAMERA_LINK_OK) return connection;
  if (!deadline.left()) return CAMERA_LINK_FAILED;
  if (cancelled()) return CAMERA_LINK_CANCELLED;
  const uint32_t linked = nowMs();
  if (const SnapBadge::WlanError ready = camera->wlan()->checkReady(); ready != SnapBadge::WlanError::None) {
    ESP_LOGW(TAG, "camera not ready (%d)", static_cast<int>(ready));
    return ready == SnapBadge::WlanError::PoweredOff ? CAMERA_LINK_OFF : CAMERA_LINK_FAILED;
  }
  if (cancelled()) return CAMERA_LINK_CANCELLED;
  if (!deadline.left()) return CAMERA_LINK_FAILED;
  camera_link_result_t result = CAMERA_LINK_FAILED;
  snapshake::Position position{};
  uint32_t joined = linked, fetched = linked;
  bool closed = false;
  {
    HotspotGuard guard(static_cast<RicohGR4 &>(*camera), closed);
    SnapBadge::WlanCredentials credentials;
    if (openHotspot(*camera, credentials) && !cancelled() &&
        snapshake::hotspot::join(credentials, std::min(kJoinLimitMs, deadline.left()), cancelled)) {
      joined = nowMs();
      result = download(*camera, known, deadline, out, position, progress, cancelled, retryKnown);
      if (result == CAMERA_LINK_OK && !cancelled()) {
        snapshake::resolveCity(position, out->metadata);
      }
    }
    fetched = nowMs();
  }
  if (!closed) result = CAMERA_LINK_HOTSPOT_UNCONFIRMED;
  else if (cancelled()) result = CAMERA_LINK_CANCELLED;
  ESP_LOGI(TAG, "%s: Bluetooth %lu ms, hotspot %lu ms, photo %lu ms, off %lu ms", camera_link_result_name(result),
           static_cast<unsigned long>(linked - start), static_cast<unsigned long>(joined - linked),
           static_cast<unsigned long>(fetched - joined), static_cast<unsigned long>(nowMs() - fetched));
  return result;
}

void camera_link_stop(void) {
  snapshake::hotspot::leave();  // finish a delayed STA_STOP before sleep
  if (!NimBLEDevice::isInitialized()) {
    return;
  }
  if (Camera *camera = savedCamera()) {
    camera->disconnect();
  }
  NimBLEDevice::deinit(false);
}
