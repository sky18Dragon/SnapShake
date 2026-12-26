/*
 * Gr4SelfieApi: the selfie app's short HTTP requests of a GR IV, also used by the GR III
 * (ISelfieApi, D-104 stage 4a, D-106 G8), on a GrTransport (portable, D-128).
 *
 * Moved from GrHttp (fetchProps, setEffect, focus, shoot, fetchLatestPhoto; ported from
 * R-Core-2 main/gr_api.cpp), then from RicohGR4Selfie: paths, bodies, timeouts and error text
 * are unchanged. A shot is taken when the camera answers the shoot request with 2xx (GR IV,
 * tech plan 6.1). JSON documents use the allocator given (the badge: PSRAM).
 * Control task only.
 */
#pragma once

#include <ArduinoJson.h>

#include <cstddef>
#include <cstdint>
#include <string>

#include "GrTransport.h"
#include "portable/CameraFeatures.h"

namespace SnapBadge {

class Gr4SelfieApi: public ISelfieApi {
 public:
  // R-Core-2 main/gr_api.cpp, main/config.h.
  static constexpr uint32_t kPropsTimeoutMs = 3500;
  static constexpr size_t kPropsBodyMaxBytes = 16 * 1024;
  static constexpr size_t kPhotoListBodyMaxBytes = 96 * 1024;
  static constexpr uint32_t kFocusSettleMs = 150;  // tech plan 6.1: focus, wait, then shoot

  // Keeps references only: `http` may be constructed after this object.
  explicit Gr4SelfieApi(GrTransport &http, ArduinoJson::Allocator *allocator = nullptr)
      : m_Http(http), m_Allocator(allocator) {}

  bool checkCamera() override { return true; }  // joined from the BLE link's own credentials
  bool readProps(SelfieProps &out) override;
  bool setEffect(const std::string &effect) override;
  // PUT xv=<value>, the sign as is (%2B is refused); success is errMsg "OK" (D-159).
  bool setExposure(const std::string &value) override;
  bool focus(uint8_t x, uint8_t y) override;
  SelfieShot shoot(uint8_t x, uint8_t y, const std::function<bool()> &allowed = {}) override;
  bool latestPhoto(CameraPhoto &out) override;
  bool listJpegs(const PhotoVisitor &visit) override;
  bool downloadPreview(const CameraPhoto &photo,
                       uint8_t *buffer,
                       size_t capacity,
                       size_t &length) override;
  const std::string &lastError() const override { return m_Http.lastError(); }

 private:
  bool readList(std::string &body);
  GrTransport &m_Http;
  ArduinoJson::Allocator *m_Allocator;
};

}  // namespace SnapBadge
