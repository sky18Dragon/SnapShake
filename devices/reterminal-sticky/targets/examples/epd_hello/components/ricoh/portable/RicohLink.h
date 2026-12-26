/*
 * RicohLink: the Bluetooth transport a Ricoh session runs on (portable, D-128).
 *
 * Everything the GR link, GATT and feature flows need from the radio and the OS: a clock,
 * the connection and its security state, bonds, GATT reads / writes / discovery /
 * notifications, passkey injection and a log line sink. On the badge Ricoh implements it with
 * NimBLE and ESP-IDF; host tests implement it with a scripted fake camera (FakeGr3), so the
 * flows in RicohSession, RicohGr3Flow and RicohShutter run unchanged on both.
 * Codes are NimBLE host codes (the shell checks the constants below against NimBLE).
 * Blocking API: one task (the camera control task) calls it; notify callbacks may come from
 * another task.
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "RicohHandles.h"

namespace SnapBadge {

class RicohLink {
 public:
  // NimBLE host codes: HCI "connection timeout" (the camera stopped answering), and ATT
  // "invalid handle", "attribute not found", "attribute not long".
  static constexpr int kReasonSupervisionTimeout = 0x208;
  static constexpr int kAttInvalidHandle = 0x101;
  static constexpr int kAttAttributeNotFound = 0x10A;
  static constexpr int kAttAttributeNotLong = 0x10B;

  enum class Level : uint8_t { Error, Warn, Info };

  struct Security {
    bool encrypted = false;
    bool bonded = false;
    bool authenticated = false;
  };

  struct GattResult {
    enum class Kind : uint8_t {
      Ok,
      StartFailed,  // the request could not be sent (code: host return code)
      Timeout,      // no answer in time
      Failed,       // the camera or the host answered an error (code: status)
    };
    Kind kind = Kind::Failed;
    int code = 0;
  };

  using Notify = std::function<void(const uint8_t *data, size_t length)>;

  virtual ~RicohLink() = default;

  // Milliseconds since boot (the shutter service compares release times with its own).
  virtual uint32_t nowMs() = 0;
  virtual void sleepMs(uint32_t ms) = 0;
  // One finished log line (no newline).
  virtual void log(Level level, const char *tag, const char *text) = 0;

  // The camera's address as text, for logs.
  virtual std::string peerText() = 0;
  virtual bool isBonded() = 0;
  virtual bool deleteBond() = 0;
  // Connect within timeoutMs (the model's security already applied). False: `error` says why.
  virtual bool connect(uint32_t timeoutMs, std::string &error) = 0;
  // Start encryption unless it runs or is done. False: `error` says why.
  virtual bool startSecurity(std::string &error) = 0;
  virtual bool isConnected() = 0;
  virtual Security security() = 0;
  // Bumped on every link loss; the reason of the last one (NimBLE host code).
  virtual uint32_t disconnectCount() = 0;
  virtual int lastDisconnectReason() = 0;
  // End the link from outside a connect (the camera's own lock-taking disconnect).
  virtual void drop() = 0;

  virtual GattResult read(uint16_t handle,
                          bool longRead,
                          std::vector<uint8_t> &value,
                          uint32_t timeoutMs) = 0;
  virtual GattResult write(uint16_t handle,
                           const uint8_t *data,
                           size_t length,
                           uint32_t timeoutMs) = 0;
  // Appends the characteristics of one service to `out` (UUIDs as the camera reports them);
  // false if the camera lacks the service or the link is gone.
  virtual bool discover(const std::string &service,
                        std::vector<RicohGr3::DiscoveredCharacteristic> &out) = 0;
  // Subscribe to a characteristic found by UUID. False: `error` says why
  // ("characteristic unavailable" / "subscribe failed").
  virtual bool subscribe(const char *service,
                         const char *characteristic,
                         Notify notify,
                         uint16_t &handle,
                         std::string &error) = 0;
  // Answer the camera's passkey request on `connection`. False: `error` says why.
  virtual bool injectPasskey(uint16_t connection, uint32_t passkey, std::string &error) = 0;
};

// printf-style line into link.log().
void logf(RicohLink &link, RicohLink::Level level, const char *tag, const char *format, ...)
    __attribute__((format(printf, 4, 5)));
// Bytes as lowercase hex pairs separated by spaces, 16 to a line (as ESP_LOG_BUFFER_HEX).
void logHex(RicohLink &link, const char *tag, const uint8_t *data, size_t length);

}  // namespace SnapBadge
