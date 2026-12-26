/*
 * GrHttp: HTTP access to the GR camera over its own Wi-Fi hotspot.
 *
 * What every GR model shares: the live view long connection (GET /v1/liveview, MJPEG),
 * and GrTransport (D-128): one short request on its own connection and a body download. The
 * model's own selfie requests are built on it in portable/Gr4SelfieApi and Gr2SelfieApi.
 * Ported from R-Core-2 (main/gr_api.cpp: openLiveView, readHttpHeaders,
 * parseHttpStatus, downloadPhotoPreview), rewritten from the Arduino client to lwIP sockets.
 * Blocking API: call from one task at a time.
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "portable/GrTransport.h"

namespace SnapBadge {

class GrHttp: public GrTransport {
 public:
  // Camera hotspot address and live view endpoint (tech plan section 5).
  static constexpr const char *kHost = "192.168.0.1";
  static constexpr uint16_t kPort = 80;
  static constexpr const char *kLiveViewPath = "/v1/liveview";
  // Timeouts and limits (R-Core-2 main/gr_api.cpp).
  static constexpr uint32_t kConnectTimeoutMs = 5000;
  static constexpr size_t kHeaderMaxBytes = 2048;
  // How long one readLiveView() call may block, so the caller can check for stop.
  static constexpr uint32_t kLiveViewReadTimeoutMs = 200;

  ~GrHttp() override;

  // Connect, send the request and consume the response headers (status must be 200).
  bool openLiveView();
  // > 0: bytes read; 0: nothing within kLiveViewReadTimeoutMs; < 0: closed or failed.
  int readLiveView(uint8_t *buffer, size_t length);
  void closeLiveView();
  bool isLiveViewOpen() const { return m_LiveSocket >= 0; }

  // GrTransport. Short requests never use the live view connection (tech plan 5).
  bool request(const char *method,
               const std::string &path,
               const std::string &form,
               uint32_t timeoutMs,
               int &status,
               std::string *body,
               size_t maxBody) override;
  bool download(const std::string &path,
                uint32_t timeoutMs,
                uint8_t *buffer,
                size_t capacity,
                size_t &length) override;
  bool fail(const std::string &error) override;
  const std::string &lastError() const override { return m_LastError; }
  void sleepMs(uint32_t ms) override;
  void logInfo(const char *tag, const std::string &text) override;

 private:
  int connectSocket();
  bool readHeaders(int socket, std::string &headers);
  // Connect, send one request, read the response headers. Returns the socket (caller
  // reads the body and closes it) or -1; contentLength is -1 when not given.
  int begin(const char *method,
            const std::string &path,
            const std::string &form,
            uint32_t timeoutMs,
            int &status,
            long &contentLength);

  int m_LiveSocket = -1;
  std::string m_LastError;
};

}  // namespace SnapBadge
