#pragma once

#include "snapshake_core.h"
#include <string>

namespace snapshake {
struct Position {
  double latitude = 0;
  double longitude = 0;
};

void parsePhotoInfo(const std::string &body, snap_metadata_t &meta, Position &position);
void resolveCity(const Position &position, snap_metadata_t &meta);
}  // namespace snapshake
