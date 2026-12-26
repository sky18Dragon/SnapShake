/*
 * Gr4SelfieApi: see Gr4SelfieApi.h. Moved from RicohGR4Selfie.cpp (from GrHttp.cpp, ported
 * from R-Core-2 main/gr_api.cpp); requests and error text unchanged.
 */
#include "Gr4SelfieApi.h"

#include <utility>

#include "GrApiParse.h"

namespace SnapBadge {

bool Gr4SelfieApi::readProps(SelfieProps &out) {
  int status = 0;
  std::string body;
  if (!m_Http.request("GET", "/v1/props", "", kPropsTimeoutMs, status, &body, kPropsBodyMaxBytes)) {
    return false;
  }
  if (!GrApi::parseProps(body.data(), body.size(), out, m_Allocator)) {
    return m_Http.fail("/v1/props: invalid JSON");
  }
  return true;
}

bool Gr4SelfieApi::setEffect(const std::string &effect) {
  if (!GrApi::validEffect(effect)) {
    return m_Http.fail("invalid image control effect");
  }
  int status = 0;
  return m_Http.request("PUT", "/v1/params/camera", "effect=" + effect,
                        GrTransport::kCommandTimeoutMs, status, nullptr,
                        GrTransport::kCommandBodyMaxBytes);
}

bool Gr4SelfieApi::setExposure(const std::string &value) {
  if (!GrApi::validExposure(value)) {
    return m_Http.fail("invalid exposure compensation");
  }
  int status = 0;
  std::string body;
  if (!m_Http.request("PUT", "/v1/params/camera", "xv=" + value, GrTransport::kCommandTimeoutMs,
                      status, &body, GrTransport::kCommandBodyMaxBytes)) {
    return false;
  }
  std::string message;
  if (!GrApi::commandOk(body.data(), body.size(), message)) {
    return m_Http.fail("exposure refused: " + (message.empty() ? "no errMsg" : message));
  }
  return true;
}

bool Gr4SelfieApi::focus(uint8_t x, uint8_t y) {
  if (x > 100 || y > 100) {
    return m_Http.fail("focus position outside 0..100");
  }
  int status = 0;
  const std::string form = "pos=" + std::to_string(x) + "," + std::to_string(y);
  return m_Http.request("POST", "/v1/lens/focus", form, GrTransport::kCommandTimeoutMs, status,
                        nullptr, GrTransport::kCommandBodyMaxBytes);
}

SelfieShot Gr4SelfieApi::shoot(uint8_t x, uint8_t y, const std::function<bool()> &allowed) {
  if (!focus(x, y)) {
    return SelfieShot::FocusFailed;
  }
  m_Http.sleepMs(kFocusSettleMs);
  if (allowed && !allowed())
    return SelfieShot::ShootFailed;
  int status = 0;
  return m_Http.request("POST", "/v1/camera/shoot", "", GrTransport::kCommandTimeoutMs, status,
                        nullptr, GrTransport::kCommandBodyMaxBytes)
             ? SelfieShot::Shot
             : SelfieShot::ShootFailed;
}

bool Gr4SelfieApi::readList(std::string &body) {
  int status = 0;
  return m_Http.request("GET", "/v1/photos", "", GrTransport::kCommandTimeoutMs, status, &body,
                        kPhotoListBodyMaxBytes);
}

bool Gr4SelfieApi::listJpegs(const PhotoVisitor &visit) {
  std::string body;
  return readList(body) && GrApi::visitPhotos(body.data(), body.size(), visit, m_Allocator);
}

bool Gr4SelfieApi::latestPhoto(CameraPhoto &out) {
  std::string body;
  if (!readList(body))
    return false;
  GrApi::PhotoRef photo;
  if (!GrApi::parseLatestPhoto(body.data(), body.size(), photo, m_Allocator)) {
    return m_Http.fail("/v1/photos: no JPEG found");
  }
  out.dir = std::move(photo.dir);
  out.file = std::move(photo.file);
  return true;
}

bool Gr4SelfieApi::downloadPreview(const CameraPhoto &photo,
                                   uint8_t *buffer,
                                   size_t capacity,
                                   size_t &length) {
  return SnapBadge::downloadPreview(m_Http, photo, buffer, capacity, length);
}

}  // namespace SnapBadge
