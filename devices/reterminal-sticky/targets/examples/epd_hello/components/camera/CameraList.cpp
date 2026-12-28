/*
 * CameraList: see CameraList.h. Ported from furble (lib/furble/CameraList.cpp, MIT).
 */
#include "CameraList.h"

#include <esp_log.h>
#include <nvs.h>

#include <cstdio>
#include <utility>

#include "BleCamera.h"
#include "portable/CameraRegistry.h"

namespace SnapBadge {

namespace {
constexpr const char *TAG = "CameraList";
constexpr const char *kNamespace = "cameras";  // tech plan section 8
constexpr const char *kListKey = "list";
}  // namespace

CameraRecords CameraList::m_Records;
std::vector<std::unique_ptr<Camera>> CameraList::m_Cameras;

void CameraList::rebuild() {
  m_Cameras.clear();
  for (size_t i = 0; i < m_Records.size(); ++i) {
    const CameraRecord &record = m_Records.at(i);
    const CameraDriver *driver = CameraRegistry::find(record.type);
    if (driver == nullptr) {
      // Kept, not dropped (D-102): a later firmware may support it again.
      ESP_LOGW(TAG, "camera %u (%s): model %lu not supported", static_cast<unsigned>(i),
               record.name.c_str(), static_cast<unsigned long>(record.type));
    }
    m_Cameras.push_back(driver != nullptr ? driver->create(record) : nullptr);
  }
}

bool CameraList::load() {
  m_Records.clear();
  nvs_handle_t handle;
  esp_err_t err = nvs_open(kNamespace, NVS_READONLY, &handle);
  if (err == ESP_ERR_NVS_NOT_FOUND) {
    rebuild();
    return true;  // nothing saved yet
  }
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "nvs_open: %s", esp_err_to_name(err));
    rebuild();
    return false;
  }
  size_t length = 0;
  err = nvs_get_blob(handle, kListKey, nullptr, &length);
  bool ok = true;
  if (err == ESP_OK && length > 0) {
    std::vector<uint8_t> blob(length);
    err = nvs_get_blob(handle, kListKey, blob.data(), &length);
    ok = err == ESP_OK && m_Records.decode(blob.data(), length);
    if (!ok) {
      ESP_LOGE(TAG, "saved list unreadable (%s), starting empty", esp_err_to_name(err));
    }
  } else if (err != ESP_ERR_NVS_NOT_FOUND) {
    ESP_LOGE(TAG, "nvs_get_blob: %s", esp_err_to_name(err));
    ok = false;
  }
  nvs_close(handle);
  rebuild();
  ESP_LOGI(TAG, "loaded %u camera(s), current %d", static_cast<unsigned>(m_Records.size()),
           m_Records.current());
  return ok;
}

bool CameraList::save() {
  nvs_handle_t handle;
  esp_err_t err = nvs_open(kNamespace, NVS_READWRITE, &handle);
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "nvs_open: %s", esp_err_to_name(err));
    return false;
  }
  const std::vector<uint8_t> blob = m_Records.encode();
  err = nvs_set_blob(handle, kListKey, blob.data(), blob.size());
  if (err == ESP_OK) {
    err = nvs_commit(handle);
  }
  nvs_close(handle);
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "save failed: %s", esp_err_to_name(err));
    return false;
  }
  return true;
}

int CameraList::add(std::unique_ptr<Camera> camera) {
  if (camera == nullptr) {
    return CameraRecords::kNone;
  }
  int index = CameraRecords::kNone;
  const auto result = m_Records.add(camera->record(), &index);
  if (result == CameraRecords::AddResult::Full) {
    ESP_LOGW(TAG, "list full (%u cameras)", static_cast<unsigned>(CameraRecords::kMaxCameras));
    return CameraRecords::kNone;
  }
  camera->setName(m_Records.at(static_cast<size_t>(index)).name);  // numbered if repeated (D-087)
  if (result == CameraRecords::AddResult::Added) {
    m_Cameras.push_back(std::move(camera));
  } else {
    m_Cameras[index] = std::move(camera);
  }
  if (!save()) {
    return CameraRecords::kNone;
  }
  ESP_LOGI(TAG, "%s camera %d", result == CameraRecords::AddResult::Added ? "added" : "updated",
           index);
  return index;
}

bool CameraList::remove(size_t index) {
  if (index >= m_Records.size()) {
    return false;
  }
  Camera *camera = m_Cameras[index].get();
  if (camera != nullptr) {
    camera->disconnect();
  }
  // Delete the bond whether or not one exists (furble); from the record, so a camera of an
  // unsupported model (no object, D-102) loses its bond too.
  const CameraRecord &record = m_Records.at(index);
  if (record.kind == IdentityKind::BleAddress) {
    BleCamera::deleteBond(record.address, record.addressType);
  } else {
    eraseHotspot(record.address);
  }
  eraseDriverData(record.address);
  m_Records.remove(index);
  m_Cameras.erase(m_Cameras.begin() + static_cast<long>(index));
  return save();
}

bool CameraList::rename(size_t index, const std::string &name) {
  if (!m_Records.rename(index, name)) {
    return false;
  }
  if (m_Cameras[index] != nullptr) {
    m_Cameras[index]->setName(m_Records.at(index).name);  // keep the (maybe connected) object
  }
  return save();
}

bool CameraList::move(size_t from, size_t to) {
  if (from >= m_Cameras.size() || to >= m_Cameras.size() || !m_Records.move(from, to)) {
    return false;
  }
  auto moved = std::move(m_Cameras[from]);
  m_Cameras.erase(m_Cameras.begin() + static_cast<long>(from));
  m_Cameras.insert(m_Cameras.begin() + static_cast<long>(to), std::move(moved));
  return save();
}

bool CameraList::select(size_t index) {
  return m_Records.select(index) && save();
}

size_t CameraList::size() {
  return m_Records.size();
}

Camera *CameraList::get(size_t index) {
  return index < m_Cameras.size() ? m_Cameras[index].get() : nullptr;
}

int CameraList::current() {
  return m_Records.current();
}

int CameraList::find(uint64_t address) {
  return m_Records.find(address);
}

const CameraRecords &CameraList::records() {
  return m_Records;
}

namespace {

// NVS keys (at most 15 characters): prefix + the 48-bit address or BSSID in 12 hex digits.
std::string identityKey(char prefix, uint64_t address) {
  char key[16];
  snprintf(key, sizeof(key), "%c%012llx", prefix,
           static_cast<unsigned long long>(address & 0xFFFFFFFFFFFFULL));
  return key;
}

constexpr char kDriverDataPrefix = 'g';  // docs/gr3_plan.md 3.3

bool readString(nvs_handle_t handle, const std::string &key, std::string &out) {
  size_t length = 0;
  if (nvs_get_str(handle, key.c_str(), nullptr, &length) != ESP_OK || length == 0) {
    return false;
  }
  std::string value(length, '\0');
  if (nvs_get_str(handle, key.c_str(), value.data(), &length) != ESP_OK) {
    return false;
  }
  value.resize(length - 1);  // the stored terminator
  out = std::move(value);
  return true;
}

}  // namespace

bool CameraList::saveHotspot(uint64_t bssid,
                             const std::string &ssid,
                             const std::string &passphrase) {
  nvs_handle_t handle;
  esp_err_t err = nvs_open(kNamespace, NVS_READWRITE, &handle);
  if (err == ESP_OK) {
    err = nvs_set_str(handle, identityKey('s', bssid).c_str(), ssid.c_str());
    if (err == ESP_OK) {
      err = nvs_set_str(handle, identityKey('p', bssid).c_str(), passphrase.c_str());
    }
    if (err == ESP_OK) {
      err = nvs_commit(handle);
    }
    nvs_close(handle);
  }
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "save hotspot failed: %s", esp_err_to_name(err));
    return false;
  }
  return true;
}

bool CameraList::loadHotspot(uint64_t bssid, WlanCredentials &out) {
  nvs_handle_t handle;
  if (nvs_open(kNamespace, NVS_READONLY, &handle) != ESP_OK) {
    return false;
  }
  WlanCredentials credentials;
  const bool ok = readString(handle, identityKey('s', bssid), credentials.ssid)
                  && readString(handle, identityKey('p', bssid), credentials.passphrase);
  nvs_close(handle);
  if (!ok) {
    return false;
  }
  credentials.valid = true;
  out = std::move(credentials);
  return true;
}

void CameraList::eraseHotspot(uint64_t bssid) {
  nvs_handle_t handle;
  if (nvs_open(kNamespace, NVS_READWRITE, &handle) != ESP_OK) {
    return;
  }
  nvs_erase_key(handle, identityKey('s', bssid).c_str());
  nvs_erase_key(handle, identityKey('p', bssid).c_str());
  nvs_commit(handle);
  nvs_close(handle);
}

bool CameraList::saveDriverData(uint64_t address, const std::vector<uint8_t> &data) {
  nvs_handle_t handle;
  esp_err_t err = nvs_open(kNamespace, NVS_READWRITE, &handle);
  if (err == ESP_OK) {
    err = nvs_set_blob(handle, identityKey(kDriverDataPrefix, address).c_str(), data.data(),
                       data.size());
    if (err == ESP_OK) {
      err = nvs_commit(handle);
    }
    nvs_close(handle);
  }
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "save driver data failed: %s", esp_err_to_name(err));
    return false;
  }
  return true;
}

bool CameraList::loadDriverData(uint64_t address, std::vector<uint8_t> &out) {
  nvs_handle_t handle;
  if (nvs_open(kNamespace, NVS_READONLY, &handle) != ESP_OK) {
    return false;
  }
  const std::string key = identityKey(kDriverDataPrefix, address);
  size_t length = 0;
  bool ok = nvs_get_blob(handle, key.c_str(), nullptr, &length) == ESP_OK && length > 0;
  if (ok) {
    out.resize(length);
    ok = nvs_get_blob(handle, key.c_str(), out.data(), &length) == ESP_OK;
  }
  nvs_close(handle);
  if (!ok) {
    out.clear();
  }
  return ok;
}

void CameraList::eraseDriverData(uint64_t address) {
  nvs_handle_t handle;
  if (nvs_open(kNamespace, NVS_READWRITE, &handle) != ESP_OK) {
    return;
  }
  // Most cameras have none: a missing key is fine.
  if (nvs_erase_key(handle, identityKey(kDriverDataPrefix, address).c_str()) == ESP_OK) {
    nvs_commit(handle);
  }
  nvs_close(handle);
}

}  // namespace SnapBadge
