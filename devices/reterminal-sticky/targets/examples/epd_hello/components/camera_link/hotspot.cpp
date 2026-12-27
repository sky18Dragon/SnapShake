#include "hotspot.h"

#include <esp_event.h>
#include <esp_log.h>
#include <esp_netif.h>
#include <esp_timer.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/event_groups.h>
#include <freertos/task.h>

#include <algorithm>
#include <atomic>
#include <cstring>

namespace snapshake::hotspot {
namespace {

constexpr const char *TAG = "hotspot";

// Timings measured for SnapBadge on a GR IV: the hotspot shows up about 2.4 s
// after WLAN on, on channel 6 or 11, and often refuses the first attempts.
constexpr uint32_t kChannelHintMs = 8000;
constexpr uint32_t kLookMs = 3000;
constexpr uint16_t kLikelyChannels = WIFI_CHANNEL_1 | WIFI_CHANNEL_6 | WIFI_CHANNEL_11;
constexpr uint32_t kRetryMs = 200;
constexpr int kRetryLimit = 20;
constexpr uint32_t kStopWaitMs = 500;

constexpr EventBits_t kGotIp = BIT0;
constexpr EventBits_t kDisconnected = BIT1;
constexpr EventBits_t kStopped = BIT2;

EventGroupHandle_t s_events;
esp_netif_t *s_netif;
bool s_ready;    // network interface and event handlers, once per boot
bool s_driver;   // Wi-Fi driver, only while in use
bool s_started;
bool s_stopping;  // stop accepted, waiting for the network stack to detach
std::atomic<uint8_t> s_reason {0};

uint32_t nowMs() {
  return static_cast<uint32_t>(esp_timer_get_time() / 1000);
}

bool ok(esp_err_t err, const char *what) {
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "%s: %s", what, esp_err_to_name(err));
  }
  return err == ESP_OK;
}

// Runs in the system event task, whose stack is too small for logging.
void onEvent(void *, esp_event_base_t base, int32_t id, void *data) {
  if (base == IP_EVENT) {
    xEventGroupSetBits(s_events, kGotIp);
  } else if (id == WIFI_EVENT_STA_STOP) {
    xEventGroupSetBits(s_events, kStopped);
  } else if (id == WIFI_EVENT_STA_DISCONNECTED) {
    s_reason = static_cast<const wifi_event_sta_disconnected_t *>(data)->reason;
    xEventGroupSetBits(s_events, kDisconnected);
  }
}

bool prepareNetwork() {
  if (s_ready) {
    return true;
  }
  if (s_events == nullptr) {
    s_events = xEventGroupCreate();
  }
  if (s_events == nullptr || !ok(esp_netif_init(), "netif")) {
    return false;
  }
  if (const esp_err_t err = esp_event_loop_create_default();
      err != ESP_ERR_INVALID_STATE && !ok(err, "event loop")) {
    return false;
  }
  if (s_netif == nullptr) {
    s_netif = esp_netif_create_default_wifi_sta();
  }
  s_ready = s_netif != nullptr
            && ok(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, onEvent, nullptr), "events")
            && ok(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, onEvent, nullptr), "events");
  return s_ready;
}

bool startRadio() {
  esp_log_level_set("wifi", ESP_LOG_WARN);  // the driver logs the hotspot name at info level
  const wifi_init_config_t config = WIFI_INIT_CONFIG_DEFAULT();
  if (!s_driver && !ok(esp_wifi_init(&config), "driver")) {
    return false;
  }
  s_driver = true;
  // The passphrase must never reach flash: no join without RAM storage.
  s_started = ok(esp_wifi_set_storage(WIFI_STORAGE_RAM), "RAM storage")
              && ok(esp_wifi_set_mode(WIFI_MODE_STA), "mode") && ok(esp_wifi_start(), "start");
  return s_started && ok(esp_wifi_set_ps(WIFI_PS_NONE), "power save off");
}

// Channel the hotspot is seen on, or 0.
uint8_t findChannel(const std::string &ssid, uint32_t budget, bool (*cancelled)()) {
  std::string name = ssid;  // the scan config takes a mutable pointer
  wifi_scan_config_t scan = {};
  scan.ssid = reinterpret_cast<uint8_t *>(name.data());
  scan.channel_bitmap.ghz_2_channels = kLikelyChannels;
  const uint32_t start = nowMs();
  while (!cancelled() && nowMs() - start < std::min(kLookMs, budget)) {
    wifi_ap_record_t found = {};
    uint16_t count = 1;
    if (!ok(esp_wifi_scan_start(&scan, true), "scan")
        || !ok(esp_wifi_scan_get_ap_records(&count, &found), "scan result")) {
      return 0;
    }
    if (count > 0) {
      ESP_LOGI(TAG, "seen after %lu ms, channel %u, rssi %d", static_cast<unsigned long>(nowMs() - start),
               found.primary, found.rssi);
      return found.primary;
    }
  }
  return 0;
}

bool startJoin(const SnapBadge::WlanCredentials &credentials, uint8_t channel) {
  wifi_config_t config = {};
  // Full-length fields carry no terminator; ESP-IDF accepts that.
  std::memcpy(config.sta.ssid, credentials.ssid.data(),
              std::min(credentials.ssid.size(), sizeof(config.sta.ssid)));
  std::memcpy(config.sta.password, credentials.passphrase.data(),
              std::min(credentials.passphrase.size(), sizeof(config.sta.password)));
  config.sta.channel = channel;
  config.sta.scan_method = WIFI_FAST_SCAN;
  const esp_err_t err = esp_wifi_set_config(WIFI_IF_STA, &config);
  config = {};
  return ok(err, "config") && ok(esp_wifi_connect(), "connect");
}

bool waitForAddress(const SnapBadge::WlanCredentials &credentials, uint32_t limitMs, bool (*cancelled)()) {
  const uint32_t start = nowMs();
  const uint8_t channel = findChannel(credentials.ssid, limitMs, cancelled);
  if (cancelled() || nowMs() - start >= limitMs) return false;
  bool hinted = channel != 0;
  xEventGroupClearBits(s_events, kGotIp | kDisconnected);
  if (!startJoin(credentials, channel)) {
    return false;
  }
  int retries = 0;
  while (nowMs() - start < limitMs) {
    const EventBits_t bits = xEventGroupWaitBits(s_events, kGotIp | kDisconnected, pdTRUE, pdFALSE,
                                                 pdMS_TO_TICKS(kRetryMs));
    if (cancelled()) return false;
    if (bits & kGotIp) {
      ESP_LOGI(TAG, "joined in %lu ms, %d retries", static_cast<unsigned long>(nowMs() - start), retries);
      return true;
    }
    if (hinted && nowMs() - start >= kChannelHintMs) {
      hinted = false;  // the channel may have changed: look on all of them
      esp_wifi_disconnect();
      if (!startJoin(credentials, 0)) {
        return false;
      }
    } else if ((bits & kDisconnected) && retries < kRetryLimit) {
      retries++;
      vTaskDelay(pdMS_TO_TICKS(kRetryMs));
      if (cancelled() || nowMs() - start >= limitMs) return false;
      ok(esp_wifi_connect(), "retry");
    }
  }
  ESP_LOGE(TAG, "join timed out, %d retries, last reason %u", retries, s_reason.load());
  return false;
}

}  // namespace

bool join(const SnapBadge::WlanCredentials &credentials, uint32_t limitMs, bool (*cancelled)()) {
  if (!credentials.valid || credentials.ssid.empty()) {
    ESP_LOGE(TAG, "no credentials");
    return false;
  }
  if (!limitMs || cancelled()) return false;
  if (s_stopping || s_started) {
    leave();
    if (s_stopping || s_started) return false;
  }
  if (prepareNetwork() && startRadio() && waitForAddress(credentials, limitMs, cancelled)) {
    return true;
  }
  leave();
  return false;
}

void leave() {
  if (s_started) {
    // Drain a pending disconnect before wiping the station configuration.
    xEventGroupClearBits(s_events, kDisconnected);
    if (esp_wifi_disconnect() == ESP_OK)
      xEventGroupWaitBits(s_events, kDisconnected, pdTRUE, pdFALSE, pdMS_TO_TICKS(kRetryMs));
    wifi_config_t empty = {};
    ok(esp_wifi_set_config(WIFI_IF_STA, &empty), "wipe");
    xEventGroupClearBits(s_events, kStopped);
    if (!ok(esp_wifi_stop(), "stop")) return;
    s_started = false;
    s_stopping = true;
  }
  if (s_stopping) {
    // lwIP still sends through the driver until the interface is down;
    // releasing the driver earlier crashes (SnapBadge D-098).
    if (!(xEventGroupWaitBits(s_events, kStopped, pdTRUE, pdFALSE, pdMS_TO_TICKS(kStopWaitMs)) & kStopped)) {
      ESP_LOGW(TAG, "station stop pending");
      return;
    }
    s_stopping = false;
  }
  if (s_driver) {
    s_driver = !ok(esp_wifi_deinit(), "release");
  }
}

}  // namespace snapshake::hotspot
