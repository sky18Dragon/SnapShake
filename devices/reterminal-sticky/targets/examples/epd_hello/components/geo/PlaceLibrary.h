/*
 * Built-in places for the GPS preset app (portable, host-tested; D-031).
 *
 * Country / region -> city, each city with centre coordinates, approximate
 * altitude and POSIX time zone. The table is generated from tools/geo/cities.json
 * by tools/gen_cities.py into PlaceTable.cpp (read-only data in flash, tech plan
 * 6.3). Saved choices refer to places by name so editing the list keeps them.
 */
#pragma once

#include <cstddef>
#include <cstdint>

#include "GeoPoint.h"

namespace SnapBadge {
namespace Places {

struct City {
  const char *name;
  double latitude;
  double longitude;
  double altitude;
  const char *timezone;  // POSIX TZ
};

struct Country {
  const char *name;
  const City *cities;
  uint16_t cityCount;
};

size_t countryCount();
// nullptr when out of range.
const Country *country(size_t index);
// Find a city by its country and city names; false if either is unknown.
bool find(const char *countryName,
          const char *cityName,
          const Country *&countryOut,
          const City *&cityOut);

GeoPoint point(const City &city);

}  // namespace Places
}  // namespace SnapBadge
