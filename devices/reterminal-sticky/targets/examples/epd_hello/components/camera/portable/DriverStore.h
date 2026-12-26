/*
 * DriverStore: a model driver's own data per camera, kept with the saved list (portable,
 * D-128). On the badge CameraList's NVS blobs (D-106 G1); in host tests an in-memory map.
 * Holds no secrets (the GR III handle cache).
 */
#pragma once

#include <cstdint>
#include <vector>

namespace SnapBadge {

class DriverStore {
 public:
  virtual ~DriverStore() = default;
  virtual bool load(uint64_t address, std::vector<uint8_t> &out) = 0;
  virtual bool save(uint64_t address, const std::vector<uint8_t> &data) = 0;
  virtual void erase(uint64_t address) = 0;
};

}  // namespace SnapBadge
