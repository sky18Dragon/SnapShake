/*
 * GrHttp: see GrHttp.h. Ported from R-Core-2 (main/gr_api.cpp), lwIP sockets.
 */
#include "GrHttp.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "esp_log.h"
#include "lwip/inet.h"
#include "lwip/sockets.h"

namespace SnapBadge {

namespace {

const char *TAG = "GrHttp";

timeval toTimeval(uint32_t ms) {
  timeval tv = {};
  tv.tv_sec = static_cast<time_t>(ms / 1000);
  tv.tv_usec = static_cast<suseconds_t>((ms % 1000) * 1000);
  return tv;
}

bool setReceiveTimeout(int socket, uint32_t ms) {
  const timeval tv = toTimeval(ms);
  return setsockopt(socket, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv)) == 0;
}

// "HTTP/1.1 200 OK" -> 200; 0 if the status line is malformed (R-Core-2 parseHttpStatus).
int parseHttpStatus(const std::string &headers) {
  const size_t space = headers.find(' ');
  if (headers.compare(0, 5, "HTTP/") != 0 || space == std::string::npos) {
    return 0;
  }
  return std::atoi(headers.c_str() + space + 1);
}

// Content-Length header value, -1 if absent (R-Core-2 parseContentLength).
long parseContentLength(const std::string &headers) {
  std::string lower = headers;
  for (char &c : lower) {
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  }
  const size_t at = lower.find("\r\ncontent-length:");
  if (at == std::string::npos) {
    return -1;
  }
  return std::strtol(headers.c_str() + at + 17, nullptr, 10);
}

bool sendAll(int socket, const std::string &data) {
  size_t sent = 0;
  while (sent < data.size()) {
    const int n = send(socket, data.data() + sent, data.size() - sent, 0);
    if (n <= 0) {
      return false;
    }
    sent += static_cast<size_t>(n);
  }
  return true;
}

bool isSuccess(int status) {
  return status >= 200 && status < 300;
}

}  // namespace

GrHttp::~GrHttp() {
  closeLiveView();
}

bool GrHttp::fail(const std::string &error) {
  m_LastError = error;
  ESP_LOGW(TAG, "%s", error.c_str());
  return false;
}

int GrHttp::connectSocket() {
  const int sock = socket(AF_INET, SOCK_STREAM, IPPROTO_IP);
  if (sock < 0) {
    fail("socket() failed errno=" + std::to_string(errno));
    return -1;
  }

  sockaddr_in address = {};
  address.sin_family = AF_INET;
  address.sin_port = htons(kPort);
  inet_pton(AF_INET, kHost, &address.sin_addr);

  // Non-blocking connect bounded by kConnectTimeoutMs.
  const int flags = fcntl(sock, F_GETFL, 0);
  fcntl(sock, F_SETFL, flags | O_NONBLOCK);
  int rc = connect(sock, reinterpret_cast<sockaddr *>(&address), sizeof(address));
  if (rc != 0 && errno == EINPROGRESS) {
    fd_set writable;
    FD_ZERO(&writable);
    FD_SET(sock, &writable);
    timeval tv = toTimeval(kConnectTimeoutMs);
    rc = select(sock + 1, nullptr, &writable, nullptr, &tv);
    if (rc > 0) {
      int error = 0;
      socklen_t length = sizeof(error);
      getsockopt(sock, SOL_SOCKET, SO_ERROR, &error, &length);
      rc = error == 0 ? 0 : -1;
    } else {
      rc = -1;
    }
  }
  if (rc != 0) {
    close(sock);
    fail(std::string("connect to ") + kHost + " failed");
    return -1;
  }
  fcntl(sock, F_SETFL, flags);
  return sock;
}

bool GrHttp::readHeaders(int socket, std::string &headers) {
  headers.clear();
  headers.reserve(512);
  // Byte by byte so no body bytes are consumed with the headers (runs once per open).
  char c = 0;
  while (headers.size() < kHeaderMaxBytes) {
    const int n = recv(socket, &c, 1, 0);
    if (n <= 0) {
      return fail("timed out reading HTTP headers");
    }
    headers.push_back(c);
    if (headers.size() >= 4 && headers.compare(headers.size() - 4, 4, "\r\n\r\n") == 0) {
      return true;
    }
  }
  return fail("HTTP header too large");
}

bool GrHttp::openLiveView() {
  closeLiveView();

  const int sock = connectSocket();
  if (sock < 0) {
    return false;
  }

  char request[128];
  const int length = std::snprintf(request, sizeof(request),
                                   "GET %s HTTP/1.1\r\nHost: %s\r\nConnection: keep-alive\r\n\r\n",
                                   kLiveViewPath, kHost);
  setReceiveTimeout(sock, kConnectTimeoutMs);
  if (send(sock, request, length, 0) != length) {
    close(sock);
    return fail("sending live view request failed");
  }

  std::string headers;
  if (!readHeaders(sock, headers)) {
    close(sock);
    return false;
  }
  const int status = parseHttpStatus(headers);
  if (status != 200) {
    close(sock);
    return fail(std::string("GET ") + kLiveViewPath + " HTTP " + std::to_string(status));
  }

  setReceiveTimeout(sock, kLiveViewReadTimeoutMs);
  m_LiveSocket = sock;
  m_LastError.clear();
  return true;
}

int GrHttp::readLiveView(uint8_t *buffer, size_t length) {
  if (m_LiveSocket < 0 || buffer == nullptr || length == 0) {
    return -1;
  }
  const int n = recv(m_LiveSocket, buffer, length, 0);
  if (n > 0) {
    return n;
  }
  if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
    return 0;
  }
  fail(n == 0 ? "live view closed by camera"
              : "live view recv failed errno=" + std::to_string(errno));
  closeLiveView();
  return -1;
}

int GrHttp::begin(const char *method,
                  const std::string &path,
                  const std::string &form,
                  uint32_t timeoutMs,
                  int &status,
                  long &contentLength) {
  status = 0;
  contentLength = -1;
  const int sock = connectSocket();
  if (sock < 0) {
    return -1;
  }
  std::string request = std::string(method) + " " + path + " HTTP/1.1\r\nHost: " + kHost + "\r\n";
  if (!form.empty()) {
    request += "Content-Type: application/x-www-form-urlencoded\r\nContent-Length: "
               + std::to_string(form.size()) + "\r\n";
  } else if (std::strcmp(method, "GET") != 0) {
    request += "Content-Length: 0\r\n";
  }
  request += "Connection: close\r\n\r\n" + form;

  setReceiveTimeout(sock, timeoutMs);
  std::string headers;
  if (!sendAll(sock, request)) {
    close(sock);
    fail(std::string(method) + " " + path + ": send failed");
    return -1;
  }
  if (!readHeaders(sock, headers)) {
    close(sock);
    return -1;
  }
  status = parseHttpStatus(headers);
  contentLength = parseContentLength(headers);
  if (!isSuccess(status)) {
    close(sock);
    fail(std::string(method) + " " + path + " HTTP " + std::to_string(status));
    return -1;
  }
  return sock;
}

bool GrHttp::request(const char *method,
                     const std::string &path,
                     const std::string &form,
                     uint32_t timeoutMs,
                     int &status,
                     std::string *body,
                     size_t maxBody) {
  long contentLength = -1;
  const int sock = begin(method, path, form, timeoutMs, status, contentLength);
  if (sock < 0) {
    return false;
  }
  if (contentLength > static_cast<long>(maxBody)) {
    close(sock);
    return fail(path + ": response too large");
  }
  // Keep the body only when the caller wants it, sized once: growing the string step by
  // step held old and new copies in internal RAM at the same time (M4 stress run: the
  // internal RAM low hit 0 KB during the selfie shots). A reservation above 16 KB lands
  // in PSRAM (CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL).
  std::string data;
  if (body != nullptr) {
    data.reserve(contentLength >= 0 ? static_cast<size_t>(contentLength) : maxBody);
  }
  size_t received = 0;
  char chunk[512];
  while (contentLength < 0 || static_cast<long>(received) < contentLength) {
    const int n = recv(sock, chunk, sizeof(chunk), 0);
    if (n <= 0) {
      break;  // closed (Connection: close) or timed out
    }
    received += static_cast<size_t>(n);
    if (received > maxBody) {
      close(sock);
      return fail(path + ": response too large");
    }
    if (body != nullptr) {
      data.append(chunk, static_cast<size_t>(n));
    }
  }
  close(sock);
  if (contentLength >= 0 && static_cast<long>(received) < contentLength) {
    return fail(path + ": response truncated");
  }
  if (body != nullptr) {
    *body = std::move(data);
  }
  m_LastError.clear();
  return true;
}

// The socket part of R-Core-2 downloadPhotoPreview; the path and the JPEG check are in
// portable/GrTransport (downloadPreview).
bool GrHttp::download(const std::string &path,
                      uint32_t timeoutMs,
                      uint8_t *buffer,
                      size_t capacity,
                      size_t &length) {
  length = 0;
  int status = 0;
  long contentLength = -1;
  const int sock = begin("GET", path, "", timeoutMs, status, contentLength);
  if (sock < 0) {
    return false;
  }
  if (contentLength <= 0 || static_cast<size_t>(contentLength) > capacity) {
    close(sock);
    return fail("preview size " + std::to_string(contentLength) + " does not fit");
  }
  while (length < static_cast<size_t>(contentLength)) {
    const int n = recv(sock, buffer + length, static_cast<size_t>(contentLength) - length, 0);
    if (n <= 0) {
      break;
    }
    length += static_cast<size_t>(n);
  }
  close(sock);
  if (length < static_cast<size_t>(contentLength)) {
    return fail("preview truncated or not JPEG");
  }
  m_LastError.clear();
  return true;
}

void GrHttp::sleepMs(uint32_t ms) {
  vTaskDelay(pdMS_TO_TICKS(ms));
}

void GrHttp::logInfo(const char *tag, const std::string &text) {
  ESP_LOGI(tag, "%s", text.c_str());
}

void GrHttp::closeLiveView() {
  if (m_LiveSocket >= 0) {
    shutdown(m_LiveSocket, SHUT_RDWR);
    close(m_LiveSocket);
    m_LiveSocket = -1;
  }
}

}  // namespace SnapBadge
