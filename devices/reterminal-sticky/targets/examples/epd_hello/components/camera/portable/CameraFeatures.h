/*
 * CameraFeatures: what a camera can do, as interfaces (portable, D-102).
 *
 * The connection service asks the linked camera for a feature (Camera::shutter(), gps(), ...)
 * and gets nullptr when the model does not have it; it never casts to a model. Model-private
 * steps (GR IV drive mode swap and its owed restore, GEO Tag check, power / mode gate before
 * the WLAN) stay inside the brand's implementation in lib/<brand>/.
 *
 * Contract for every method: blocking, called on the camera control task only (tech plan
 * section 3). Results are codes, not text: the service keeps the user-facing (Chinese) wording.
 * A success that the UI reports as done ("shot", "written") comes from the camera's own
 * acknowledgement, never from "request sent" (CLAUDE.md section 4).
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <ctime>
#include <functional>
#include <string>
#include <vector>

#include "GeoPoint.h"
#include "portable/WlanCredentials.h"

namespace SnapBadge {

/* ---------------------------------- Shutter --------------------------------- */

enum class ShotMode : uint8_t {
  Single,          // immediate
  CameraTimer2s,   // the camera's own 2 s self-timer
  CameraTimer10s,  // the camera's own 10 s self-timer
};

// Milliseconds after the request was sent; -1 = not seen.
struct ShotTiming {
  uint32_t ackMs = 0;        // request written (write response)
  int32_t countdownMs = -1;  // first notification with countdown > 0
  int32_t captureMs = -1;    // first notification with capturing = 1: the receipt
  int32_t doneMs = -1;       // capturing back to 0 after a capture
  uint32_t notifyCount = 0;
};

struct ShotResult {
  enum class Error : uint8_t {
    None,
    OwedRestoreFailed,  // could not put back a drive mode owed from an earlier link
    DriveReadFailed,
    DriveWriteFailed,
    ReleaseFailed,  // the request itself was not accepted
  };
  Error error = Error::None;
  bool driveChanged = false;  // a temporary drive mode was set for this shot
  bool restored = true;       // false: the user's drive mode is owed until the next link
  uint32_t releaseAtMs = 0;   // when the request went out (same clock as the caller's)
  ShotTiming timing;          // error None and timing.captureMs < 0: no receipt

  bool shot() const { return error == Error::None && timing.captureMs >= 0; }
};

class IShutter {
 public:
  virtual ~IShutter() = default;
  // onReleasing runs right before the request is sent (the service shows "shooting").
  virtual ShotResult shoot(ShotMode mode,
                           const std::function<void()> &onReleasing,
                           const std::function<bool()> &allowed = {}) = 0;
  // Put back what an earlier link still owes (drive mode); true when nothing is owed now.
  virtual bool settleOwed() = 0;
};

/* --------------------------------- Location --------------------------------- */

class ICameraClock {
 public:
  virtual ~ICameraClock() = default;
  // Camera wall time, with no UTC offset. Never change the camera's clock.
  virtual bool readLocalTime(std::tm &out) = 0;
};

struct UtcTime {
  uint16_t year = 0;
  uint8_t month = 0;
  uint8_t day = 0;
  uint8_t hour = 0;
  uint8_t minute = 0;
  uint8_t second = 0;
};

struct GpsResult {
  enum class Error : uint8_t {
    None,
    SettingReadFailed,  // the camera's "record location" setting
    SettingEnableFailed,
    InvalidFix,   // point or time out of range for the camera
    WriteFailed,  // not acknowledged
  };
  Error error = Error::None;
  bool settingTurnedOn = false;  // this write switched the camera's "record location" on
};

class IGpsWriter {
 public:
  virtual ~IGpsWriter() = default;
  virtual GpsResult write(const GeoPoint &point, const UtcTime &utc) = 0;
};

/* ------------------------------- Camera hotspot ------------------------------ */

enum class WlanError : uint8_t {
  None,
  StateUnreadable,  // power state could not be read
  PoweredOff,
  ModeBlocked,  // e.g. menu / transfer mode: the camera refuses its WLAN
  SwitchFailed,
  CredentialsFailed,  // the WLAN was switched off again
};

// The badge switches the camera's hotspot on and learns how to join it.
class IWlanControl {
 public:
  virtual ~IWlanControl() = default;
  virtual WlanError checkReady() = 0;
  virtual WlanError enable(WlanCredentials &out) = 0;
  virtual bool disable() = 0;
};

/* ----------------------------------- Link ----------------------------------- */

// Signal strength of the live link (finder, tech plan 6.4).
class ILinkRssi {
 public:
  virtual ~ILinkRssi() = default;
  virtual bool read(int &rssi) = 0;
};

// BLE connection parameters, in BLE units: interval 1.25 ms, supervision timeout 10 ms.
struct LinkTiming {
  uint16_t minInterval = 0;
  uint16_t maxInterval = 0;
  uint16_t latency = 0;
  uint16_t timeout = 0;
};

// The camera may adjust or refuse a request; it is applied asynchronously (D-091).
class ILinkTiming {
 public:
  virtual ~ILinkTiming() = default;
  virtual bool read(LinkTiming &out) = 0;
  virtual bool request(const LinkTiming &timing) = 0;
};

// Image control (filter) and exposure compensation of the selfie app, as the camera reports it.
struct SelfieProps {
  std::string effect;                   // current image control id
  std::vector<std::string> effectList;  // ids the camera offers, in camera order; empty: none
  // Exposure compensation (D-159): the camera's own text ("-1.3", "0.0", "+0.7"), sent back as
  // is. Empty list: the mode cannot take it (M, GR II).
  std::string exposure;
  std::vector<std::string> exposureList;  // low to high, as the camera lists them
};

// A photo on the camera's card.
struct CameraPhoto {
  std::string dir;
  std::string file;
};

enum class SelfieShot : uint8_t {
  Shot,  // the camera answered that it took the shot
  FocusFailed,
  ShootFailed,  // not accepted, or no answer
};

// The short requests of the selfie app over the camera hotspot (tech plan 6.1, D-104 stage 4a),
// each on its own connection, never the live view one. Only while the badge is on the hotspot.
// False on failure, reason in lastError() (a log line, not for the screen).
class ISelfieApi {
 public:
  static constexpr uint8_t kCenterFocus = 50;  // focus position in percent of the frame

  virtual ~ISelfieApi() = default;
  // Right after joining the hotspot: the camera there is this model (a request where the model
  // can tell, D-104), so a wrong hotspot is not streamed from.
  virtual bool checkCamera() = 0;
  virtual bool readProps(SelfieProps &out) = 0;
  virtual bool setEffect(const std::string &effect) = 0;
  // Exposure compensation `value` from SelfieProps::exposureList; true only when the camera
  // says it took it (D-159). Read the props again to see what it shows.
  virtual bool setExposure(const std::string &value) = 0;
  // Touch focus. x, y: 0..100 percent of the frame, origin top left.
  virtual bool focus(uint8_t x, uint8_t y) = 0;
  // Focus at x, y as the model does it (GR IV: focus, wait, shoot; tech plan 6.1), then shoot.
  virtual SelfieShot shoot(uint8_t x, uint8_t y, const std::function<bool()> &allowed = {}) = 0;
  virtual bool latestPhoto(CameraPhoto &out) = 0;
  using PhotoVisitor = std::function<void(const std::string &, const std::string &)>;
  // False means unsupported or incomplete. Discard partial results on failure.
  virtual bool listJpegs(const PhotoVisitor &) { return false; }
  // Album JPEG of `photo` into `buffer`; false if it does not fit or is not a JPEG.
  virtual bool downloadPreview(const CameraPhoto &photo,
                               uint8_t *buffer,
                               size_t capacity,
                               size_t &length) = 0;
  virtual const std::string &lastError() const = 0;
};

}  // namespace SnapBadge
