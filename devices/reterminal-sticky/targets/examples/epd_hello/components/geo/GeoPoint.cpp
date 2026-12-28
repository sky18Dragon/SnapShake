#include "GeoPoint.h"

#include <cmath>

namespace SnapBadge {

bool GeoPoint::isValid() const {
  if (!std::isfinite(latitude) || !std::isfinite(longitude) || !std::isfinite(altitude)) {
    return false;
  }
  return latitude >= -90.0 && latitude <= 90.0 && longitude >= -180.0 && longitude <= 180.0
         && altitude >= kMinAltitude && altitude <= kMaxAltitude;
}

}  // namespace SnapBadge
