// Only requested while camera_link_fetch owns the GR hotspot. No redirects,
// logging of names/EXIF, re-encoding, or full-size JPEG buffer.
#include "camera_link.h"
#include <GrHttp.h>
#include <portable/GrApiParse.h>
#include <esp_http_client.h>
#include <esp_timer.h>
#include <cstdlib>
#include <unistd.h>

uint32_t camera_link_original(const char *name, int fd, camera_cancel_fn cancelled) {
  constexpr int kBlock = 8192;
  constexpr uint32_t kLimit = 64u * 1024u * 1024u;
  constexpr int64_t kBudgetUs = 90000000;
  if (!name || !*name || fd < 0 || cancelled()) return 0;
  const int64_t start = esp_timer_get_time();
  const std::string path = "/v1/photos/" + SnapBadge::GrApi::encodePath(name);
  esp_http_client_config_t cfg{};
  cfg.host = SnapBadge::GrHttp::kHost;
  cfg.port = SnapBadge::GrHttp::kPort;
  cfg.path = path.c_str();  // No ?size=view on the original.
  cfg.transport_type = HTTP_TRANSPORT_OVER_TCP;
  cfg.disable_auto_redirect = true;
  cfg.buffer_size = kBlock;
  cfg.timeout_ms = 5000;
  char *block = static_cast<char *>(std::malloc(kBlock));
  if (!block) return 0;
  esp_http_client_handle_t http = esp_http_client_init(&cfg);
  uint32_t saved = 0;
  if (http && esp_http_client_open(http, 0) == ESP_OK) {
    const int64_t length = esp_http_client_fetch_headers(http);
    if (length >= 0 && length <= kLimit && esp_http_client_get_status_code(http) == 200) {
      uint32_t total = 0;
      while (!cancelled() && esp_timer_get_time() - start < kBudgetUs) {
        const int n = esp_http_client_read(http, block, kBlock);
        if (n < 0 || static_cast<uint32_t>(n) > kLimit - total || cancelled()) break;
        if (n && write(fd, block, n) != n) break;
        total += n;
        // Drain any bytes already buffered during fetch_headers, including
        // the last block of a chunked transfer, before accepting the file.
        if ((length > 0 && total == length) || n == 0) {
          if ((!length || total == length) && esp_http_client_is_complete_data_received(http)) saved = total;
          break;
        }
      }
    }
    esp_http_client_close(http);
  }
  if (http) esp_http_client_cleanup(http);
  std::free(block);
  return saved;
}
