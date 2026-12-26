/*
 * CameraRegistry: the camera models this firmware supports, one driver per model (D-102).
 *
 * A driver bundles what the upper layers need before a camera object exists: create one from a
 * saved record, discover cameras nearby, pair one, and watch an unconnected camera's advertising
 * RSSI for the finder. Drivers are added explicitly at boot (main/services/connection/
 * camera_drivers.cpp), not by static self-registration: components are static libraries and
 * the linker drops object files nothing references. A saved record whose model has no driver
 * stays in the list with no camera object ("unsupported model"). Not thread safe: register at
 * boot, then use from the camera control task only.
 */
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "CameraRecords.h"

namespace SnapBadge {

class Camera;

// A camera seen while scanning for pairing; pass it back to the same model's driver.
struct DiscoveredCamera {
  uint32_t model = 0;    // CameraRecord::type
  std::string name;      // as advertised; may be empty
  uint64_t address = 0;  // 48-bit Bluetooth address
  uint8_t addressType = 0;
  int rssi = -127;
};

struct CameraDriver {
  uint32_t model = 0;            // CameraRecord::type
  const char *displayName = "";  // shown for a discovered camera without a name
  // A camera object for a saved record (not connected).
  std::unique_ptr<Camera> (*create)(const CameraRecord &record) = nullptr;
  // Scan and return this model's cameras nearby, best first; blocks for the model's scan time.
  std::vector<DiscoveredCamera> (*discover)() = nullptr;
  // Pair a camera discover() returned; the connected camera, or nullptr (reason in the log).
  std::unique_ptr<Camera> (*pair)(const DiscoveredCamera &found) = nullptr;
  // Finder: passive watch of an unconnected camera's advertising RSSI (never connects).
  bool (*watchStart)(const CameraRecord &record) = nullptr;
  void (*watchStop)() = nullptr;
  bool (*watchRead)(int &rssi, uint32_t &heardAtMs) = nullptr;
  // Optional, Wi-Fi only models added by hotspot (D-104 D2): with the badge joined to a hotspot,
  // the camera there is this model. nullptr: the model is not added this way.
  bool (*confirmOnHotspot)() = nullptr;
};

class CameraRegistry {
 public:
  // False if the model is already registered or a function is missing.
  static bool add(const CameraDriver &driver);
  // The driver for a model, nullptr if this firmware does not support it.
  static const CameraDriver *find(uint32_t model);
  // In registration order.
  static const std::vector<CameraDriver> &all();
};

}  // namespace SnapBadge
