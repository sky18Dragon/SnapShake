/*
 * CameraList: saved cameras in NVS and their Camera objects (furble CameraList).
 *
 * Ported from furble (lib/furble/CameraList.{h,cpp}, MIT): load / save / remove,
 * the bond is deleted together with the camera. SnapBadge changes: at most 4
 * cameras and a current camera (CameraRecords), one versioned blob in the NVS
 * namespace "cameras" (tech plan section 8) instead of furble's index + entries,
 * and brand construction through the model's driver in CameraRegistry so lib/camera
 * does not include brand code (D-011, D-102). A record whose model has no driver
 * stays in the list with no object: get() returns nullptr for it. Call from the
 * camera control task only.
 */
#pragma once

#include <memory>
#include <vector>

#include "Camera.h"
#include "portable/CameraRecords.h"

namespace SnapBadge {

class CameraList {
 public:
  // Read the saved list from NVS and create the camera objects (drivers registered first).
  static bool load();
  // Add or update a camera that was just paired; returns its index or CameraRecords::kNone.
  static int add(std::unique_ptr<Camera> camera);
  // Delete a camera and its bond.
  static bool remove(size_t index);
  static bool rename(size_t index, const std::string &name);
  static bool move(size_t from, size_t to);
  static bool select(size_t index);

  static size_t size();
  static Camera *get(size_t index);
  static int current();
  static int find(uint64_t address);
  static const CameraRecords &records();

  // The hotspot of a Wi-Fi only camera (GR II, D-104 D1): SSID and passphrase in the same NVS
  // namespace, keyed by the camera's identity (its BSSID), outside the list blob. Never logged.
  // remove() erases it with the camera.
  static bool saveHotspot(uint64_t bssid, const std::string &ssid, const std::string &passphrase);
  // False if none is saved; out.valid is set on success.
  static bool loadHotspot(uint64_t bssid, WlanCredentials &out);
  static void eraseHotspot(uint64_t bssid);
  // Bytes a model's driver keeps per camera (GR III: its discovered handles, D-106 G1), in the
  // same namespace, keyed by the camera's identity; opaque here. remove() erases it.
  static bool saveDriverData(uint64_t address, const std::vector<uint8_t> &data);
  // False if none is saved.
  static bool loadDriverData(uint64_t address, std::vector<uint8_t> &out);
  static void eraseDriverData(uint64_t address);

 private:
  static bool save();
  static void rebuild();

  static CameraRecords m_Records;
  static std::vector<std::unique_ptr<Camera>> m_Cameras;
};

}  // namespace SnapBadge
