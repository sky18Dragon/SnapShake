/*
 * Built-in places: see PlaceLibrary.h. The data lives in the generated PlaceTable.cpp.
 */
#include "PlaceLibrary.h"

#include <cstring>

namespace SnapBadge {
namespace Places {

bool find(const char *countryName,
          const char *cityName,
          const Country *&countryOut,
          const City *&cityOut) {
  if (countryName == nullptr || cityName == nullptr) {
    return false;
  }
  for (size_t i = 0; i < countryCount(); ++i) {
    const Country *c = country(i);
    if (std::strcmp(c->name, countryName) != 0) {
      continue;
    }
    for (uint16_t j = 0; j < c->cityCount; ++j) {
      if (std::strcmp(c->cities[j].name, cityName) == 0) {
        countryOut = c;
        cityOut = &c->cities[j];
        return true;
      }
    }
    return false;
  }
  return false;
}

GeoPoint point(const City &city) {
  return GeoPoint {city.latitude, city.longitude, city.altitude};
}

}  // namespace Places
}  // namespace SnapBadge
