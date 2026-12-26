/*
 * GR HTTP API response parsing (portable, host-tested).
 *
 * Ported from R-Core-2 (main/gr_api.cpp: parsePropsJson, validEffectValue,
 * considerPhotoRecord, splitPhotoPath, photoSequence, photoTime, encodePathSegment),
 * rewritten with std::string and ArduinoJson 7 for both /v1/props and /v1/photos.
 */
#pragma once

#include <ArduinoJson.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "portable/CameraFeatures.h"

namespace SnapBadge {
namespace GrApi {

// Image control ("effect") ids are at most 48 characters of [A-Za-z0-9_] (R-Core-2).
constexpr size_t kMaxEffectLength = 48;

// Exposure compensation values are short decimals with a sign ("+0.7", "-1.3", "0.0", D-159).
constexpr size_t kMaxExposureLength = 6;

// What /v1/props gives the selfie app: the image control (ISelfieApi, D-104 4a) and the
// exposure compensation ("xv", "xvList", D-159).
using CameraProps = SelfieProps;

struct PhotoRef {
  std::string dir;
  std::string file;
  int64_t sortTime = 0;
  uint32_t sortIndex = 0;  // last number in the file name (R0001234.JPG -> 1234)
};

// `allocator`: where the parsed document lives while parsing (nullptr: ArduinoJson's default,
// malloc). The document is many small blocks, one per string; /v1/photos lists every file on
// the card, so the caller may keep them out of a scarce heap.

// /v1/props body -> props; false if the body is not a JSON object.
bool parseProps(const char *json,
                size_t length,
                CameraProps &out,
                ArduinoJson::Allocator *allocator = nullptr);

// /v1/photos body -> newest JPEG (by time, then file number); false if none.
bool visitPhotos(const char *json,
                 size_t length,
                 const ISelfieApi::PhotoVisitor &visit,
                 ArduinoJson::Allocator *allocator = nullptr);

bool parseLatestPhoto(const char *json,
                      size_t length,
                      PhotoRef &out,
                      ArduinoJson::Allocator *allocator = nullptr);

// GR II (D-104): GET /_gr/objs body ({"dirs":[{"name","files":[{"n","d","o","s"}]}]}, field
// names from the official GR Remote gr-app.js) -> newest JPEG in DCF order (folder name, then
// the file number); false if none.
bool parseLatestObject(const char *json,
                       size_t length,
                       PhotoRef &out,
                       ArduinoJson::Allocator *allocator = nullptr);

// {errCode, errMsg} of a command; true only when errMsg is "OK", as the official GR Remote
// decides (GR II, D-104). The GR IV answers a refused exposure write with HTTP 200 and errMsg
// "Bad Request" (D-159). `message`: the errMsg seen (empty if none).
bool commandOk(const char *json, size_t length, std::string &message);

// GR II (D-104): GET v1/constants/device; false unless the body names a model.
struct DeviceInfo {
  std::string model;
  std::string firmwareVersion;  // as the camera sends it (string or number)
};
bool parseDevice(const char *json, size_t length, DeviceInfo &out);

bool validEffect(const std::string &effect);
// [+-]digits[.digits], at most kMaxExposureLength characters.
bool validExposure(const std::string &value);

// Percent-encode a path ("/" kept) for a request line.
std::string encodePath(const std::string &value);

// The next effect after `current` in `list` (wraps); empty if the list is empty.
std::string nextEffect(const CameraProps &props);

}  // namespace GrApi
}  // namespace SnapBadge
