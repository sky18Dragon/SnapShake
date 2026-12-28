// Only per-file values from the GR IV. Never log the response or coordinates.
#include "photo_info.h"
#include "PlaceLibrary.h"
#include <ArduinoJson.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string_view>

namespace snapshake {
namespace {

bool positive(std::string_view s) {
  return !s.empty() && s.size() <= 6 && s.find_first_not_of("0123456789") == s.npos &&
         s.find_first_not_of('0') != s.npos;
}

std::string exposure(const char *av, const char *tv, const char *sv) {
  std::string line;
  auto add = [&](const std::string &field) {
    if (!line.empty()) line += "   ";
    line += field;
  };
  const std::string_view aperture(av), shutter(tv);
  const size_t dot = aperture.find('.');
  if (aperture.size() <= 5 && positive(aperture.substr(0, dot)) &&
      (dot == aperture.npos || (dot + 2 == aperture.size() && av[dot + 1] >= '0' && av[dot + 1] <= '9'))) {
    add(std::string("f/") + av);
  }
  // GR's "1.50" means 1/50 second. Do not parse it as a decimal.
  const size_t sep = shutter.find('.');
  if (sep != shutter.npos && positive(shutter.substr(0, sep)) && positive(shutter.substr(sep + 1))) {
    const std::string numerator(shutter.substr(0, sep)), denominator(shutter.substr(sep + 1));
    add(numerator + (denominator == "1" ? "" : "/" + denominator) + "s");
  }
  if (positive(sv)) add(std::string("ISO ") + sv);
  return line;
}

Position readPosition(const char *value) {
  // Five fields on GR IV 1.20. Only WGS84 can be used with the city centres.
  const std::string_view gps(value);
  if (std::count(gps.begin(), gps.end(), ',') != 4 || !gps.ends_with(",WGS84")) return {};
  char *end = nullptr;
  const double lat = std::strtod(value, &end);
  if (end == value || *end != ',') return {};
  const char *next = end + 1;
  const double lon = std::strtod(next, &end);
  if (end == next || *end != ',' || !std::isfinite(lat) || !std::isfinite(lon) ||
      std::abs(lat) > 90 || std::abs(lon) > 180) return {};
  return {lat, lon};
}
}  // namespace

void parsePhotoInfo(const std::string &body, snap_metadata_t &meta, Position &position) {
  meta = {};
  meta.orientation = 1;
  position = {};
  JsonDocument filter, data;
  for (const char *key : {"errCode", "orientation", "aspectRatio", "cameraModel", "av", "tv", "sv", "gpsInfo"})
    filter[key] = true;
  if (deserializeJson(data, body, DeserializationOption::Filter(filter)) || data["errCode"] != 200) return;
  const int orientation = data["orientation"] | 1;
  if (orientation == 3 || orientation == 6 || orientation == 8) meta.orientation = orientation;
  const std::string_view ratio = data["aspectRatio"] | "";
  if (ratio == "4:3") meta.aspect = SNAP_ASPECT_4_3;
  if (ratio == "3:2") meta.aspect = SNAP_ASPECT_3_2;
  if (ratio == "1:1") meta.aspect = SNAP_ASPECT_1_1;
  if (ratio == "16:9") meta.aspect = SNAP_ASPECT_16_9;
  std::string_view model = data["cameraModel"] | "";
  while (!model.empty() && model.back() == ' ') model.remove_suffix(1);
  if (!model.empty() && model.size() < sizeof(meta.model) &&
      std::all_of(model.begin(), model.end(), [](char c) { return c >= 32 && c <= 126; }))
    std::memcpy(meta.model, model.data(), model.size());
  const auto line = exposure(data["av"] | "", data["tv"] | "", data["sv"] | "");
  std::snprintf(meta.exposure, sizeof(meta.exposure), "%s", line.c_str());
  position = readPosition(data["gpsInfo"] | "");
}

void resolveCity(const Position &position, snap_metadata_t &meta) {
  meta.city[0] = '\0';
  if (position.latitude == 0 && position.longitude == 0) return;
  // Equirectangular distances near the fix. Reject ambiguous matches and
  // remote points instead of labelling every picture with the nearest city.
  const double scale = std::cos(position.latitude * 0.017453292519943295);
  double first = 1e6, second = 1e6;
  const char *name = "";
  for (size_t i = 0; i < SnapBadge::Places::countryCount(); ++i) {
    const auto &country = *SnapBadge::Places::country(i);
    for (size_t j = 0; j < country.cityCount; ++j) {
      const auto &city = country.cities[j];
      const double dy = city.latitude - position.latitude;
      if (std::abs(dy) > 0.2) continue;
      const double dx = (city.longitude - position.longitude) * scale;
      const double km = 111.195 * std::sqrt(dx * dx + dy * dy);
      if (km < first) {
        second = first;
        first = km;
        name = city.name;
      } else if (km < second) {
        second = km;
      }
    }
  }
  if (first <= 15 && second - first >= 5) std::snprintf(meta.city, sizeof(meta.city), "%s", name);
}
}  // namespace snapshake
