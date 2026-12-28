/*
 * RicohHandles: the ATT handles a Bluetooth GR is driven by (portable, host-tested).
 *
 * The GR IV has fixed handles (RicohGr4Protocol.h). The GR III family uses the same UUIDs
 * at other handles (docs/gr3_research.md section 6.2), so its driver finds them by UUID
 * once and caches them per camera with the camera's firmware version (D-106 G1,
 * docs/gr3_plan.md 4.2). Only characteristics read or written by handle are here: the
 * capture status notification is subscribed through NimBLE's discovered objects.
 * UUIDs from the GR III 2.21 firmware analysis, checked against a real GR III 1.92.
 */
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace SnapBadge {

enum class GattItem : uint8_t {
  ModelNumber,       // DIS Model Number String, "RICOH GR III"
  FirmwareRevision,  // DIS Firmware Revision String, "1.92" (GR III cache check)
  DriveMode,
  OperationRequest,
  PowerState,
  OperationMode,
  GeoTag,
  GpsInfo,
  WlanSwitch,
  WlanSsid,
  WlanPassphrase,
  WlanChannel,    // GR III
  WlanSecurity,   // GR IV
  WlanFrequency,  // GR IV
  WlanBssid,      // GR IV
  DateTime,       // optional; older caches with fewer entries trigger rediscovery
  Count,
};

constexpr size_t kGattItemCount = static_cast<size_t>(GattItem::Count);

struct RicohHandles {
  std::array<uint16_t, kGattItemCount> handle {};  // 0: the model has no such characteristic

  uint16_t operator[](GattItem item) const { return handle[static_cast<size_t>(item)]; }
  uint16_t &operator[](GattItem item) { return handle[static_cast<size_t>(item)]; }
};

namespace RicohGr4 {

// The GR IV's fixed handles (RicohGr4Protocol.h); it has no firmware revision or channel
// characteristic in use.
RicohHandles handleTable();

}  // namespace RicohGr4

// Where a GR III characteristic is found: service and characteristic UUID.
struct GattLocation {
  GattItem item;
  const char *service;
  const char *characteristic;
};

namespace RicohGr3 {

// Every characteristic the GR III driver uses by handle. Date Time is optional.
const std::vector<GattLocation> &gattLocations();

// One characteristic found by discovery (UUIDs in any case, 16-bit as "2a24" or "0x2a24").
struct DiscoveredCharacteristic {
  std::string service;
  std::string characteristic;
  uint16_t handle = 0;
};

// Fill `out` from a discovery; false (with the first missing item in `missing`) if a
// required characteristic was not found.
bool resolveHandles(const std::vector<DiscoveredCharacteristic> &found,
                    RicohHandles &out,
                    GattItem &missing);

// Cache record for NVS: format version, firmware revision, handles. No secrets.
constexpr size_t kMaxFirmwareLength = 16;
bool encodeCache(const std::string &firmware,
                 const RicohHandles &handles,
                 std::vector<uint8_t> &out);
// False if the record is from another format version, truncated, or lacks a required
// handle: the caller discovers again.
bool decodeCache(const uint8_t *data, size_t length, std::string &firmware, RicohHandles &handles);

}  // namespace RicohGr3

// Lowercase 128-bit form of a UUID string ("2A24" / "0x2a24" -> "00002a24-0000-1000-...").
std::string normalizeUuid(const std::string &uuid);

}  // namespace SnapBadge
