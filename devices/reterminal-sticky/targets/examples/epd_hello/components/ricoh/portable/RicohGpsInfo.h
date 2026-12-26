/*
 * RICOH GPS Information characteristic payload (portable, host-tested).
 *
 * Layout per dm-zharov/ricoh-gr-bluetooth-api (gps_control_command/gps_information.md,
 * Unlicense): 32 bytes, packed
 *   latitude, longitude, altitude : float64, big-endian
 *   year                          : sint16, LITTLE-endian
 *   month, day, hours, minutes, seconds : sint8
 *   datum                         : sint8, always 0 (WGS84)
 * The timestamp is when the fix was acquired, in UTC. (furble calls the last byte
 * "centisecond"; the protocol doc defines it as the datum.)
 *
 * The camera only accepts it while its GEO Tag setting (A36AFDCF) is enabled.
 * furble instead writes 0x01 to 9111CDD0 first, which on GR IV is the WLAN
 * switch (M1 finding); SnapBadge never does that.
 */
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include <GeoPoint.h>

namespace SnapBadge {
namespace RicohGr4 {

struct UtcTime {
  uint16_t year;
  uint8_t month;
  uint8_t day;
  uint8_t hour;
  uint8_t minute;
  uint8_t second;

  bool isValid() const;
};

constexpr size_t kGpsInfoSize = 32;
constexpr uint8_t kDatumWgs84 = 0;
using GpsInfoPayload = std::array<uint8_t, kGpsInfoSize>;

// Returns false (payload untouched) if the point or the time is invalid.
bool encodeGpsInfo(const GeoPoint &point, const UtcTime &time, GpsInfoPayload &out);
// Inverse of encodeGpsInfo, used to check a read-back value. `datum` is the last byte.
bool decodeGpsInfo(const uint8_t *data,
                   size_t length,
                   GeoPoint &point,
                   UtcTime &time,
                   uint8_t &datum);

}  // namespace RicohGr4
}  // namespace SnapBadge
