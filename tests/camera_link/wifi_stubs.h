#pragma once
#include <cassert>
#include <cstdint>
#include <cstdio>

using esp_err_t = int;
using esp_event_base_t = int;
using EventBits_t = uint32_t;
using EventGroupHandle_t = uint32_t *;
using esp_netif_t = int;
constexpr int ESP_OK = 0, ESP_ERR_INVALID_STATE = -1, ESP_LOG_WARN = 1;
constexpr int WIFI_EVENT = 1, IP_EVENT = 2, WIFI_EVENT_STA_STOP = 3, WIFI_EVENT_STA_DISCONNECTED = 4;
constexpr int ESP_EVENT_ANY_ID = -1, IP_EVENT_STA_GOT_IP = 5;
constexpr int WIFI_STORAGE_RAM = 1, WIFI_MODE_STA = 1, WIFI_IF_STA = 1, WIFI_PS_NONE = 0, WIFI_FAST_SCAN = 0;
constexpr int WIFI_CHANNEL_1 = 1, WIFI_CHANNEL_6 = 32, WIFI_CHANNEL_11 = 1024;
constexpr int BIT0 = 1, BIT1 = 2, BIT2 = 4, pdTRUE = 1, pdFALSE = 0;
#define ESP_LOGI(tag, ...) do { (void)(tag); if (false) std::printf(__VA_ARGS__); } while (0)
#define ESP_LOGE ESP_LOGI
#define ESP_LOGW ESP_LOGI
#define WIFI_INIT_CONFIG_DEFAULT() 0
#define pdMS_TO_TICKS(t) (t)
using wifi_init_config_t = int;
struct wifi_scan_config_t { uint8_t *ssid; struct { uint16_t ghz_2_channels; } channel_bitmap; };
struct wifi_ap_record_t { uint8_t primary; int rssi; };
struct wifi_config_t { struct { uint8_t ssid[32], password[64], channel; int scan_method; } sta; };
struct wifi_event_sta_disconnected_t { uint8_t reason; };

using Handler = void (*)(void *, int, int32_t, void *);
inline Handler event;
inline uint32_t bits, clockMs;
inline int netif, starts, wipes, releases, stops;
inline bool delayedStop, ram, online = true;
inline auto esp_err_to_name(int) { return "error"; }
inline void esp_log_level_set(const char *, int) {}
inline int64_t esp_timer_get_time() { return clockMs * 1000; }
inline void vTaskDelay(uint32_t ms) { clockMs += ms; }
inline auto xEventGroupCreate() { return &bits; }
inline void xEventGroupSetBits(EventGroupHandle_t g, int b) { *g |= b; }
inline void xEventGroupClearBits(EventGroupHandle_t g, int b) { *g &= ~b; }
inline uint32_t xEventGroupWaitBits(EventGroupHandle_t g, int mask, int clear, int, uint32_t ms) {
    auto result = *g & mask;
    if (!result) clockMs += ms;
    if (clear) *g &= ~mask;
    return result;
}
inline int esp_netif_init() { return 0; }
inline int esp_event_loop_create_default() { return 0; }
inline auto esp_netif_create_default_wifi_sta() { return &netif; }
inline int esp_event_handler_register(int, int, Handler fn, void *) { event = fn; return 0; }
inline int esp_wifi_init(const int *) { ram = false; return 0; }
inline int esp_wifi_set_storage(int s) { ram = s == WIFI_STORAGE_RAM; return 0; }
inline int esp_wifi_set_mode(int) { return 0; }
inline int esp_wifi_start() { assert(ram); ++starts; return 0; }
inline int esp_wifi_set_ps(int) { return 0; }
inline int esp_wifi_scan_start(wifi_scan_config_t *, bool) { clockMs += 100; return 0; }
inline int esp_wifi_scan_get_ap_records(uint16_t *, wifi_ap_record_t *ap) { ap->primary = 6; return 0; }
inline int esp_wifi_set_config(int, wifi_config_t *config) {
    assert(ram);
    if (!config->sta.ssid[0]) { assert(!config->sta.password[0]); ++wipes; }
    return 0;
}
inline int esp_wifi_connect() { if (online) event(nullptr, IP_EVENT, IP_EVENT_STA_GOT_IP, nullptr); return 0; }
inline int esp_wifi_disconnect() {
    wifi_event_sta_disconnected_t status{};
    event(nullptr, WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, &status);
    return 0;
}
inline void stopped() { event(nullptr, WIFI_EVENT, WIFI_EVENT_STA_STOP, nullptr); }
inline int esp_wifi_stop() { assert(wipes > stops); ++stops; if (!delayedStop) stopped(); return 0; }
inline int esp_wifi_deinit() { ++releases; return 0; }
