/*
 * CameraRecords: the saved camera list (portable, host-tested).
 *
 * Product rule (design doc 2.5 / 3): up to 4 saved cameras, rename / reorder /
 * delete, one of them is the current camera. Tech plan section 8: stored in the
 * NVS namespace "cameras" (model, name, address and the current index). This
 * class holds the list and its blob encoding; CameraList does the NVS I/O.
 * Replaces the index + per-entry layout of furble's CameraList (MIT).
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace SnapBadge {

// How a camera is identified (D-105): Bluetooth cameras by their BLE address, Wi-Fi only
// cameras (GR II) by the BSSID of their hotspot. Both are 48-bit MAC values.
enum class IdentityKind : uint8_t {
  BleAddress = 0,
  WifiBssid = 1,
};

struct CameraRecord {
  uint32_t type = 0;  // Camera::Type value
  std::string name;   // shown to the user, at most kMaxNameLength bytes
  IdentityKind kind = IdentityKind::BleAddress;
  uint64_t address = 0;     // 48-bit identity: BLE address, or the hotspot BSSID
  uint8_t addressType = 0;  // BLE address type (0 for a Wi-Fi camera)
};

class CameraRecords {
 public:
  static constexpr size_t kMaxCameras = 4;
  static constexpr size_t kMaxNameLength = 31;
  static constexpr int kNone = -1;

  enum class AddResult : uint8_t { Added, Updated, Full };

  // Same identity (kind and address) -> update that entry in place; otherwise append if there
  // is room.
  // The name is made unique among the other entries (D-087): "GR IV", "GR IV 2", ...
  AddResult add(const CameraRecord &record, int *index = nullptr);
  // Removing the current camera leaves no current camera.
  bool remove(size_t index);
  bool rename(size_t index, const std::string &name);
  // Move one entry; the current camera stays the same camera.
  bool move(size_t from, size_t to);
  bool select(size_t index);
  void clear();

  size_t size() const { return m_Records.size(); }
  const CameraRecord &at(size_t index) const { return m_Records[index]; }
  int current() const { return m_Current; }
  int find(uint64_t address) const;

  // Versioned blob for NVS. decode() leaves the list unchanged on malformed input. A list of
  // Bluetooth cameras only is still written as version 1, so older firmware can read it
  // (D-102); a Wi-Fi camera needs version 2. decode() reads both.
  std::vector<uint8_t> encode() const;
  bool decode(const uint8_t *data, size_t length);

  static std::string clampName(const std::string &name);
  // D-087: name itself if no other entry (address excluded) uses it, else name + " N"
  // with the smallest free N from 2; clamped to kMaxNameLength.
  std::string uniqueName(const std::string &name, uint64_t address) const;

 private:
  bool nameTaken(const std::string &name, uint64_t address) const;

  std::vector<CameraRecord> m_Records;
  int m_Current = kNone;
};

}  // namespace SnapBadge
