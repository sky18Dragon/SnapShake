#pragma once
#include <cstdint>
struct esp_http_client_config_t {
    const char *host, *path;
    int port, transport_type, buffer_size, timeout_ms;
    bool disable_auto_redirect;
};
enum { HTTP_TRANSPORT_OVER_TCP, ESP_OK };
using esp_http_client_handle_t = void *;
int64_t esp_timer_get_time();
void *esp_http_client_init(esp_http_client_config_t *);
int esp_http_client_open(void *, int);
int64_t esp_http_client_fetch_headers(void *);
int esp_http_client_get_status_code(void *);
int esp_http_client_read(void *, char *, int);
bool esp_http_client_is_complete_data_received(void *);
void esp_http_client_close(void *);
void esp_http_client_cleanup(void *);
