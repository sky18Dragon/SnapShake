/*
 * GR HTTP API response parsing: see GrApiParse.h. Ported from R-Core-2 (main/gr_api.cpp).
 */
#include "GrApiParse.h"

#include <ArduinoJson.h>

#include <algorithm>
#include <cctype>
#include <initializer_list>
#include <utility>

namespace SnapBadge {
namespace GrApi {

namespace {

JsonDocument makeDocument(ArduinoJson::Allocator *allocator) {
  return allocator != nullptr ? JsonDocument(allocator) : JsonDocument();
}

std::string stringAlias(JsonObjectConst object, std::initializer_list<const char *> keys) {
  for (const char *key : keys) {
    JsonVariantConst value = object[key];
    if (value.is<const char *>()) {
      return value.as<const char *>();
    }
  }
  return std::string();
}

// Last run of digits in the file name (R0001234.JPG -> 1234).
uint32_t photoSequence(const std::string &file) {
  uint32_t value = 0;
  uint32_t current = 0;
  bool inDigits = false;
  for (char c : file) {
    if (c >= '0' && c <= '9') {
      current = current * 10U + static_cast<uint32_t>(c - '0');
      inDigits = true;
    } else if (inDigits) {
      value = current;
      current = 0;
      inDigits = false;
    }
  }
  return inDigits ? current : value;
}

int64_t photoTime(JsonObjectConst object) {
  for (const char *key :
       {"datetime", "date", "createdAt", "created", "modifiedAt", "mtime", "time"}) {
    JsonVariantConst value = object[key];
    if (value.is<int64_t>()) {
      return value.as<int64_t>();
    }
    if (value.is<const char *>()) {
      const char *text = value.as<const char *>();
      bool digits = text != nullptr && text[0] != '\0';
      int64_t parsed = 0;
      for (const char *p = text; digits && *p; ++p) {
        if (*p < '0' || *p > '9') {
          digits = false;
        } else {
          parsed = parsed * 10 + (*p - '0');
        }
      }
      if (digits) {
        return parsed;
      }
    }
  }
  return 0;
}

void splitPath(const std::string &raw, std::string &dir, std::string &file) {
  const size_t start = raw.find_first_not_of('/');
  const std::string clean = start == std::string::npos ? std::string() : raw.substr(start);
  const size_t slash = clean.rfind('/');
  if (slash != std::string::npos) {
    if (dir.empty()) {
      dir = clean.substr(0, slash);
    }
    file = clean.substr(slash + 1);
  } else {
    file = clean;
  }
}

bool isJpeg(const std::string &file) {
  std::string lower = file;
  std::transform(lower.begin(), lower.end(), lower.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  auto endsWith = [&lower](const char *suffix) {
    const std::string s(suffix);
    return lower.size() >= s.size() && lower.compare(lower.size() - s.size(), s.size(), s) == 0;
  };
  return endsWith(".jpg") || endsWith(".jpeg");
}

void consider(const PhotoRef &candidate,
              PhotoRef &best,
              bool &found,
              const ISelfieApi::PhotoVisitor &visit) {
  if (candidate.file.empty() || !isJpeg(candidate.file)) {
    return;
  }
  if (visit) {
    visit(candidate.dir, candidate.file);
    return;
  }
  const bool newer =
      !found || candidate.sortTime > best.sortTime
      || (candidate.sortTime == best.sortTime && candidate.sortIndex >= best.sortIndex);
  if (newer) {
    best = candidate;
    found = true;
  }
}

bool considerRecord(JsonVariantConst value,
                    const std::string &inheritedDir,
                    PhotoRef &best,
                    bool &found,
                    const ISelfieApi::PhotoVisitor &visit) {
  if (value.is<const char *>()) {
    PhotoRef candidate;
    candidate.dir = inheritedDir;
    splitPath(value.as<const char *>(), candidate.dir, candidate.file);
    candidate.sortIndex = photoSequence(candidate.file);
    consider(candidate, best, found, visit);
    return !candidate.file.empty();
  }
  if (!value.is<JsonObjectConst>()) {
    return false;
  }
  const JsonObjectConst object = value.as<JsonObjectConst>();
  std::string dir =
      stringAlias(object, {"dir", "directory", "directoryName", "folder", "folderName", "pathDir"});
  if (dir.empty()) {
    dir = inheritedDir;
  }
  for (const char *collection : {"files", "photos"}) {
    JsonArrayConst nested = object[collection].as<JsonArrayConst>();
    if (!nested.isNull()) {
      std::string nestedDir = dir.empty() ? stringAlias(object, {"name", "path"}) : dir;
      for (JsonVariantConst item : nested) {
        if (!considerRecord(item, nestedDir, best, found, visit) && visit)
          return false;
      }
      return true;
    }
  }
  const std::string raw = stringAlias(
      object, {"file", "filename", "fileName", "name", "pathName", "path", "href", "url"});
  if (raw.empty()) {
    return false;
  }
  PhotoRef candidate;
  candidate.dir = dir;
  splitPath(raw, candidate.dir, candidate.file);
  candidate.sortTime = photoTime(object);
  candidate.sortIndex = photoSequence(candidate.file);
  consider(candidate, best, found, visit);
  return !candidate.file.empty();
}

}  // namespace

bool validEffect(const std::string &effect) {
  if (effect.empty() || effect.size() > kMaxEffectLength) {
    return false;
  }
  return std::all_of(effect.begin(), effect.end(),
                     [](unsigned char c) { return std::isalnum(c) || c == '_'; });
}

bool validExposure(const std::string &value) {
  if (value.empty() || value.size() > kMaxExposureLength) {
    return false;
  }
  size_t at = value[0] == '+' || value[0] == '-' ? 1 : 0;
  size_t digits = 0;
  while (at < value.size() && std::isdigit(static_cast<unsigned char>(value[at]))) {
    ++at;
    ++digits;
  }
  if (digits == 0) {
    return false;
  }
  if (at < value.size() && value[at] == '.') {
    ++at;
    size_t fraction = 0;
    while (at < value.size() && std::isdigit(static_cast<unsigned char>(value[at]))) {
      ++at;
      ++fraction;
    }
    if (fraction == 0) {
      return false;
    }
  }
  return at == value.size();
}

bool parseProps(const char *json,
                size_t length,
                CameraProps &out,
                ArduinoJson::Allocator *allocator) {
  JsonDocument document = makeDocument(allocator);
  if (json == nullptr || deserializeJson(document, json, length)
      || !document.is<JsonObjectConst>()) {
    return false;
  }
  out = CameraProps {};
  const JsonObjectConst root = document.as<JsonObjectConst>();
  if (root["effect"].is<const char *>()) {
    out.effect = root["effect"].as<const char *>();
  }
  for (JsonVariantConst item : root["effectList"].as<JsonArrayConst>()) {
    if (item.is<const char *>() && validEffect(item.as<const char *>())) {
      out.effectList.emplace_back(item.as<const char *>());
    }
  }
  // D-159: a list with any value we could not send back is dropped whole, so the steps stay
  // the camera's own.
  if (root["xv"].is<const char *>() && validExposure(root["xv"].as<const char *>())) {
    out.exposure = root["xv"].as<const char *>();
  }
  for (JsonVariantConst item : root["xvList"].as<JsonArrayConst>()) {
    if (!item.is<const char *>() || !validExposure(item.as<const char *>())) {
      out.exposureList.clear();
      break;
    }
    out.exposureList.emplace_back(item.as<const char *>());
  }
  return true;
}

static bool walkPhotos(const char *json,
                       const ISelfieApi::PhotoVisitor &visit,
                       size_t length,
                       PhotoRef &out,
                       ArduinoJson::Allocator *allocator) {
  JsonDocument document = makeDocument(allocator);
  if (json == nullptr || deserializeJson(document, json, length)) {
    return false;
  }
  bool collection = false;
  bool found = false;
  PhotoRef best;
  JsonVariantConst root = document.as<JsonVariantConst>();
  if (root.is<JsonArrayConst>()) {
    collection = true;
    for (JsonVariantConst item : root.as<JsonArrayConst>()) {
      if (!considerRecord(item, std::string(), best, found, visit) && visit)
        return false;
    }
  } else if (root.is<JsonObjectConst>()) {
    const JsonObjectConst object = root.as<JsonObjectConst>();
    for (const char *key :
         {"photos", "items", "list", "files", "data", "entries", "dirs", "directories"}) {
      JsonArrayConst array = object[key].as<JsonArrayConst>();
      if (array.isNull()) {
        continue;
      }
      collection = true;
      for (JsonVariantConst item : array) {
        if (!considerRecord(item, std::string(), best, found, visit) && visit)
          return false;
      }
      break;
    }
    if (!collection) {
      considerRecord(root, std::string(), best, found, visit);
    }
  }
  if (found) {
    out = best;
  }
  return visit ? collection : found;
}

bool parseLatestPhoto(const char *json,
                      size_t length,
                      PhotoRef &out,
                      ArduinoJson::Allocator *allocator) {
  return walkPhotos(json, {}, length, out, allocator);
}

bool visitPhotos(const char *json,
                 size_t length,
                 const ISelfieApi::PhotoVisitor &visit,
                 ArduinoJson::Allocator *allocator) {
  PhotoRef ignored;
  return visit && walkPhotos(json, visit, length, ignored, allocator);
}

bool parseLatestObject(const char *json,
                       size_t length,
                       PhotoRef &out,
                       ArduinoJson::Allocator *allocator) {
  JsonDocument document = makeDocument(allocator);
  if (json == nullptr || deserializeJson(document, json, length)) {
    return false;
  }
  bool found = false;
  PhotoRef best;
  for (JsonVariantConst dir : document["dirs"].as<JsonArrayConst>()) {
    const char *dirName = dir["name"].as<const char *>();
    if (dirName == nullptr) {
      continue;
    }
    for (JsonVariantConst file : dir["files"].as<JsonArrayConst>()) {
      const char *name = file["n"].as<const char *>();
      if (name == nullptr || !isJpeg(name)) {
        continue;
      }
      PhotoRef candidate;
      candidate.dir = dirName;
      candidate.file = name;
      candidate.sortIndex = photoSequence(candidate.file);
      const bool newer = !found || candidate.dir > best.dir
                         || (candidate.dir == best.dir && candidate.sortIndex >= best.sortIndex);
      if (newer) {
        best = std::move(candidate);
        found = true;
      }
    }
  }
  if (found) {
    out = best;
  }
  return found;
}

bool commandOk(const char *json, size_t length, std::string &message) {
  message.clear();
  JsonDocument document;
  if (json == nullptr || deserializeJson(document, json, length)) {
    return false;
  }
  const char *errMsg = document["errMsg"].as<const char *>();
  if (errMsg == nullptr) {
    return false;
  }
  message = errMsg;
  return message == "OK";
}

bool parseDevice(const char *json, size_t length, DeviceInfo &out) {
  JsonDocument document;
  if (json == nullptr || deserializeJson(document, json, length)) {
    return false;
  }
  const char *model = document["model"].as<const char *>();
  if (model == nullptr || model[0] == '\0') {
    return false;
  }
  out = DeviceInfo {};
  out.model = model;
  JsonVariantConst version = document["firmwareVersion"];
  if (version.is<const char *>()) {
    out.firmwareVersion = version.as<const char *>();
  } else if (!version.isNull()) {
    serializeJson(version, out.firmwareVersion);
  }
  return true;
}

std::string encodePath(const std::string &value) {
  static const char kHex[] = "0123456789ABCDEF";
  std::string encoded;
  encoded.reserve(value.size() + 8);
  for (unsigned char c : value) {
    if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~' || c == '/') {
      encoded += static_cast<char>(c);
    } else {
      encoded += '%';
      encoded += kHex[c >> 4];
      encoded += kHex[c & 0x0F];
    }
  }
  return encoded;
}

std::string nextEffect(const CameraProps &props) {
  if (props.effectList.empty()) {
    return std::string();
  }
  const auto it = std::find(props.effectList.begin(), props.effectList.end(), props.effect);
  if (it == props.effectList.end() || it + 1 == props.effectList.end()) {
    return props.effectList.front();
  }
  return *(it + 1);
}

}  // namespace GrApi
}  // namespace SnapBadge
