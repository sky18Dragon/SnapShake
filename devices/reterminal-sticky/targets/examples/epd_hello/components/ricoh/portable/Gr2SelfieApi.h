/*
 * Gr2SelfieApi: the selfie app's short HTTP requests of a GR II (ISelfieApi, D-104), on a
 * GrTransport (portable, D-128; moved from RicohGR2Selfie).
 *
 * The GR II has no /v1/props and lists photos at /_gr/objs; its commands answer
 * {errCode, errMsg} and only errMsg "OK" counts (D-104 D6). Requests follow the official GR
 * Remote web app (gr-remote.js, gr-app.js) and the user's RICOH-GR-Live-View-Shooting
 * (src/brands/ricoh/gr2/Gr2HttpShutter.cpp, verified on a GR II): the shot is
 * camera/shoot?af=camera, and on "Precondition Failed" shoot/start + shoot/finish.
 * No image control in this pilot (D-104 Q5): readProps() gives an empty list.
 * Log tag RicohGR2. Control task only.
 */
#pragma once

#include <ArduinoJson.h>

#include <cstddef>
#include <cstdint>
#include <string>

#include "GrTransport.h"
#include "portable/CameraFeatures.h"

namespace SnapBadge {

class Gr2SelfieApi: public ISelfieApi {
 public:
  static constexpr size_t kObjectListBodyMaxBytes = 96 * 1024;  // as the GR IV photo list
  static constexpr uint32_t kShootPhaseGapMs = 80;  // between start and finish (Gr2HttpShutter)

  // Keeps references only: `http` may be constructed after this object.
  explicit Gr2SelfieApi(GrTransport &http, ArduinoJson::Allocator *allocator = nullptr)
      : m_Http(http), m_Allocator(allocator) {}

  // The camera on the hotspot is a GR II (GET /v1/constants/device).
  bool checkCamera() override;
  bool readProps(SelfieProps &out) override;
  bool setEffect(const std::string &effect) override;
  bool setExposure(const std::string &value) override;  // not offered (no /v1/props, D-159)
  bool focus(uint8_t x, uint8_t y) override;
  SelfieShot shoot(uint8_t x, uint8_t y, const std::function<bool()> &allowed = {}) override;
  bool latestPhoto(CameraPhoto &out) override;
  bool downloadPreview(const CameraPhoto &photo,
                       uint8_t *buffer,
                       size_t capacity,
                       size_t &length) override;
  const std::string &lastError() const override { return m_Http.lastError(); }

 private:
  // POST a command; true only when the camera answers errMsg "OK". `message`: the errMsg.
  bool command(const std::string &path, const std::string &form, std::string &message);

  GrTransport &m_Http;
  ArduinoJson::Allocator *m_Allocator;
};

}  // namespace SnapBadge
