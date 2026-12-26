/*
 * SnapBadge geo library (portable, host-tested; no ESP-IDF dependencies).
 *
 * GeoPoint: a preset location written to the camera (product design doc 2.2).
 */
#pragma once

namespace SnapBadge {

struct GeoPoint {
  double latitude;   // degrees, [-90, 90]
  double longitude;  // degrees, [-180, 180]
  double altitude;   // metres above sea level

  // Altitude bounds: below the Dead Sea shore to above Everest, with margin.
  static constexpr double kMinAltitude = -500.0;
  static constexpr double kMaxAltitude = 9000.0;

  // True when every field is finite and inside its range; invalid points must be
  // rejected before saving or writing to a camera.
  bool isValid() const;
};

}  // namespace SnapBadge
