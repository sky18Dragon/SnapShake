/*
 * Gr2SelfieApi: see Gr2SelfieApi.h. Moved from RicohGR2Selfie.cpp; the shot sequence is
 * ported from the user's RICOH-GR-Live-View-Shooting (src/brands/ricoh/gr2/Gr2HttpShutter.cpp,
 * Gr2ShutterPolicy.cpp), except that an answer without errMsg is not a shot here (D-104 D6).
 */
#include "Gr2SelfieApi.h"

#include <utility>

#include "GrApiParse.h"

namespace SnapBadge {

namespace {

constexpr const char *TAG = "RicohGR2";
constexpr size_t kCommandBodyMaxBytes = GrTransport::kCommandBodyMaxBytes;
constexpr uint32_t kTimeoutMs = GrTransport::kCommandTimeoutMs;

// "GR II" but not "GR III" / "GR IIIx".
bool isGr2Model(const std::string &model) {
  const size_t at = model.find("GR II");
  return at != std::string::npos && (at + 5 == model.size() || model[at + 5] != 'I');
}

}  // namespace

bool Gr2SelfieApi::checkCamera() {
  int status = 0;
  std::string body;
  if (!m_Http.request("GET", "/v1/constants/device", "", kTimeoutMs, status, &body,
                      kCommandBodyMaxBytes)) {
    return false;
  }
  GrApi::DeviceInfo device;
  if (!GrApi::parseDevice(body.data(), body.size(), device)) {
    return m_Http.fail("/v1/constants/device: no model");
  }
  m_Http.logInfo(TAG, "camera " + device.model + ", firmware " + device.firmwareVersion);
  if (!isGr2Model(device.model)) {
    return m_Http.fail("not a GR II: " + device.model);
  }
  return true;
}

bool Gr2SelfieApi::readProps(SelfieProps &out) {
  out = SelfieProps {};  // no image control in the pilot (D-104 Q5)
  return true;
}

bool Gr2SelfieApi::setEffect(const std::string &) {
  return m_Http.fail("image control not supported on GR II");
}

bool Gr2SelfieApi::setExposure(const std::string &) {
  return m_Http.fail("exposure compensation not supported on GR II");
}

bool Gr2SelfieApi::command(const std::string &path, const std::string &form, std::string &message) {
  int status = 0;
  std::string body;
  message.clear();
  if (!m_Http.request("POST", path, form, kTimeoutMs, status, &body, kCommandBodyMaxBytes)) {
    return false;
  }
  if (!GrApi::commandOk(body.data(), body.size(), message)) {
    return m_Http.fail(path + ": " + (message.empty() ? std::string("no errMsg") : message));
  }
  return true;
}

bool Gr2SelfieApi::focus(uint8_t x, uint8_t y) {
  if (x > 100 || y > 100) {
    return m_Http.fail("focus position outside 0..100");
  }
  std::string message;
  return command("/v1/lens/focus/lock", "pos=" + std::to_string(x) + "," + std::to_string(y),
                 message);
}

// The camera focuses itself (af=camera); a touch focus point locked before stays the camera's.
SelfieShot Gr2SelfieApi::shoot(uint8_t, uint8_t, const std::function<bool()> &allowed) {
  if (allowed && !allowed())
    return SelfieShot::ShootFailed;
  std::string message;
  if (command("/v1/camera/shoot?af=camera", "", message)) {
    return SelfieShot::Shot;
  }
  if (message != "Precondition Failed") {
    return SelfieShot::ShootFailed;
  }
  // Older states want the press / release pair (GR Remote, Gr2HttpShutter).
  if (!command("/v1/camera/shoot/start?af=camera", "", message)) {
    return SelfieShot::ShootFailed;
  }
  m_Http.sleepMs(kShootPhaseGapMs);
  return command("/v1/camera/shoot/finish", "", message) ? SelfieShot::Shot
                                                         : SelfieShot::ShootFailed;
}

bool Gr2SelfieApi::latestPhoto(CameraPhoto &out) {
  int status = 0;
  std::string body;
  if (!m_Http.request("GET", "/_gr/objs", "", kTimeoutMs, status, &body, kObjectListBodyMaxBytes)) {
    return false;
  }
  GrApi::PhotoRef photo;
  if (!GrApi::parseLatestObject(body.data(), body.size(), photo, m_Allocator)) {
    return m_Http.fail("/_gr/objs: no JPEG found");
  }
  out.dir = std::move(photo.dir);
  out.file = std::move(photo.file);
  return true;
}

bool Gr2SelfieApi::downloadPreview(const CameraPhoto &photo,
                                   uint8_t *buffer,
                                   size_t capacity,
                                   size_t &length) {
  return SnapBadge::downloadPreview(m_Http, photo, buffer, capacity, length);
}

}  // namespace SnapBadge
