/*
 * Camera: see Camera.h. Ported from furble (lib/furble/Camera.cpp, MIT).
 */
#include "Camera.h"

#include <esp_log.h>

namespace SnapBadge {

namespace {

constexpr const char *TAG = "Camera";

}  // namespace

Camera::Camera(Type type, const CameraRecord &record)
    : m_Name(record.name),
      m_Kind(record.kind),
      m_Address(record.address),
      m_AddressType(record.addressType),
      m_Type(type) {}

CameraRecord Camera::record() const {
  CameraRecord record;
  record.type = static_cast<uint32_t>(m_Type);
  record.name = m_Name;
  record.kind = m_Kind;
  record.address = m_Address;
  record.addressType = m_AddressType;
  return record;
}

bool Camera::connect(bool pairNew) {
  const std::lock_guard<std::mutex> lock(m_Mutex);
  const bool ok = _connect(pairNew);
  if (!ok) {
    _disconnect();
  }
  return ok;
}

void Camera::disconnect() {
  const std::lock_guard<std::mutex> lock(m_Mutex);
  _disconnect();
}

void Camera::linkDown(int reason) {
  ESP_LOGI(TAG, "%s disconnected reason=%d (0x%X)", m_Name.c_str(), reason,
           static_cast<unsigned>(reason));
  m_Connected = false;
  m_LastDisconnectReason = reason;
  m_DisconnectCount.fetch_add(1);
}

}  // namespace SnapBadge
