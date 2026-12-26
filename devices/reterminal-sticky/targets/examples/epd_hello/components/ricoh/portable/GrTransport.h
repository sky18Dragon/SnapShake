/*
 * GrTransport: the HTTP transport a GR's selfie requests run on (portable, D-128).
 *
 * On the badge GrHttp implements it with lwIP sockets on the camera's hotspot; host tests
 * implement it with a scripted camera (FakeGrHttp), so Gr4SelfieApi and Gr2SelfieApi run
 * unchanged on both. One short request per connection (tech plan 5); the live view stream is
 * GrHttp's own and not part of it. Blocking API: one task at a time.
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "portable/CameraFeatures.h"

namespace SnapBadge {

class GrTransport {
 public:
  // Short requests (R-Core-2 main/gr_api.cpp, main/config.h).
  static constexpr uint32_t kCommandTimeoutMs = 5000;
  static constexpr size_t kCommandBodyMaxBytes = 4096;
  // Album picture size (D-088): "view" is 720x480, about 56 KB (GR IV, 2026-11-28 probe;
  // "thumb" is 160x120, "xs" 1920x1280 / 1.4 MB, other values are not images).
  static constexpr const char *kPreviewSize = "view";

  virtual ~GrTransport() = default;

  // One short request on its own connection: send, read up to maxBody bytes of the body into
  // `body` (nullptr: discard). `form` goes in the body (x-www-form-urlencoded). False on a
  // non-2xx status, a body over maxBody or cut short (lastError() says which).
  virtual bool request(const char *method,
                       const std::string &path,
                       const std::string &form,
                       uint32_t timeoutMs,
                       int &status,
                       std::string *body,
                       size_t maxBody) = 0;
  // GET `path` into `buffer`. False on a non-2xx status, a body that does not fit
  // ("preview size N does not fit") or that ends early ("preview truncated or not JPEG").
  virtual bool download(const std::string &path,
                        uint32_t timeoutMs,
                        uint8_t *buffer,
                        size_t capacity,
                        size_t &length) = 0;

  // Record `error` as lastError(); returns false.
  virtual bool fail(const std::string &error) = 0;
  virtual const std::string &lastError() const = 0;
  virtual void sleepMs(uint32_t ms) = 0;
  virtual void logInfo(const char *tag, const std::string &text) = 0;
};

// Album JPEG of `photo` (kPreviewSize) into `buffer`; false if it does not fit or is not a
// JPEG. Shared by every GR model.
bool downloadPreview(GrTransport &http,
                     const CameraPhoto &photo,
                     uint8_t *buffer,
                     size_t capacity,
                     size_t &length);

}  // namespace SnapBadge
