/*
 * RicohHandles: see RicohHandles.h.
 */
#include "RicohHandles.h"

#include <cctype>
#include <utility>

#include "RicohGr4Protocol.h"

namespace SnapBadge {

namespace {

constexpr const char *kBluetoothBaseSuffix = "-0000-1000-8000-00805f9b34fb";
constexpr size_t kShortUuidLength = 4;
constexpr uint8_t kCacheVersion = 1;

// Services and characteristics not used by the GR IV fixed-handle code (gr3_research.md 6.2).
constexpr const char *kDeviceInfoServiceUuid = "180a";
constexpr const char *kModelNumberCharUuid = "2a24";
constexpr const char *kFirmwareRevisionCharUuid = "2a26";
constexpr const char *kDriveModeCharUuid = "B29E6DE3-1AEC-48C1-9D05-02CEA57CE664";
constexpr const char *kOperationRequestCharUuid = "559644B8-E0BC-4011-929B-5CF9199851E7";
constexpr const char *kPowerStateCharUuid = "B58CE84C-0666-4DE9-BEC8-2D27B27B3211";
constexpr const char *kDateTimeCharUuid = "FA46BBDD-8A8F-4796-8CF3-AA58949B130A";
constexpr const char *kOperationModeCharUuid = "1452335A-EC7F-4877-B8AB-0F72E18BB295";
#ifdef SNAPBADGE_GPS_WRITER
constexpr const char *kGeoTagCharUuid = "A36AFDCF-6B67-4046-9BE7-28FB67DBC071";
#endif
constexpr const char *kWlanSsidCharUuid = "90638E5A-E77D-409D-B550-78F7E1CA5AB4";
constexpr const char *kWlanPassphraseCharUuid = "0F38279C-FE9E-461B-8596-81287E8C9A81";
constexpr const char *kWlanChannelCharUuid = "51DE6EBC-0F22-4357-87E4-B1FA1D385AB8";
// furble's "Location Control" service holds the WLAN characteristics (gr3_research.md 6.2).
constexpr const char *kWlanServiceUuid = RicohGr4::kLocationControlServiceUuid;
constexpr const char *kWlanSwitchCharUuid = RicohGr4::kLocationControlCharUuid;

}  // namespace

std::string normalizeUuid(const std::string &uuid) {
  std::string out;
  out.reserve(uuid.size());
  for (char c : uuid) {
    out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
  }
  if (out.rfind("0x", 0) == 0) {
    out.erase(0, 2);
  }
  if (out.size() == kShortUuidLength) {
    out = "0000" + out + kBluetoothBaseSuffix;
  }
  return out;
}

namespace RicohGr4 {

RicohHandles handleTable() {
  RicohHandles h;
  h[GattItem::ModelNumber] = kModelNumberHandle;
  h[GattItem::DriveMode] = kDriveModeHandle;
  h[GattItem::OperationRequest] = kOperationRequestHandle;
  h[GattItem::PowerState] = kPowerStateHandle;
  h[GattItem::DateTime] = kDateTimeHandle;
  h[GattItem::OperationMode] = kOperationModeHandle;
#ifdef SNAPBADGE_GPS_WRITER
  h[GattItem::GeoTag] = kGeoTagHandle;
  h[GattItem::GpsInfo] = kGpsInfoHandle;
#endif
  h[GattItem::WlanSwitch] = kWlanPowerHandle;
  h[GattItem::WlanSsid] = kWlanSsidHandle;
  h[GattItem::WlanPassphrase] = kWlanPassphraseHandle;
  h[GattItem::WlanSecurity] = kWlanSecurityHandle;
  h[GattItem::WlanFrequency] = kWlanFrequencyHandle;
  h[GattItem::WlanBssid] = kWlanBssidHandle;
  return h;
}

}  // namespace RicohGr4

namespace RicohGr3 {

const std::vector<GattLocation> &gattLocations() {
  static const std::vector<GattLocation> locations = {
      {GattItem::ModelNumber,      kDeviceInfoServiceUuid,         kModelNumberCharUuid      },
      {GattItem::FirmwareRevision, kDeviceInfoServiceUuid,         kFirmwareRevisionCharUuid },
      {GattItem::DriveMode,        RicohGr4::kShootingServiceUuid, kDriveModeCharUuid        },
      {GattItem::OperationRequest, RicohGr4::kShootingServiceUuid, kOperationRequestCharUuid },
      {GattItem::PowerState,       RicohGr4::kCameraServiceUuid,   kPowerStateCharUuid       },
      {GattItem::DateTime,         RicohGr4::kCameraServiceUuid,   kDateTimeCharUuid         },
      {GattItem::OperationMode,    RicohGr4::kCameraServiceUuid,   kOperationModeCharUuid    },
#ifdef SNAPBADGE_GPS_WRITER
      {GattItem::GeoTag,           RicohGr4::kCameraServiceUuid,   kGeoTagCharUuid           },
      {GattItem::GpsInfo,          RicohGr4::kGpsServiceUuid,      RicohGr4::kGpsInfoCharUuid},
#endif
      {GattItem::WlanSwitch,       kWlanServiceUuid,               kWlanSwitchCharUuid       },
      {GattItem::WlanSsid,         kWlanServiceUuid,               kWlanSsidCharUuid         },
      {GattItem::WlanPassphrase,   kWlanServiceUuid,               kWlanPassphraseCharUuid   },
      {GattItem::WlanChannel,      kWlanServiceUuid,               kWlanChannelCharUuid      },
  };
  return locations;
}

namespace {

bool complete(const RicohHandles &handles, GattItem &missing) {
  for (const GattLocation &location : gattLocations()) {
    if (location.item != GattItem::DateTime && handles[location.item] == 0) {
      missing = location.item;
      return false;
    }
  }
  return true;
}

}  // namespace

bool resolveHandles(const std::vector<DiscoveredCharacteristic> &found,
                    RicohHandles &out,
                    GattItem &missing) {
  RicohHandles handles;
  for (const GattLocation &location : gattLocations()) {
    const std::string service = normalizeUuid(location.service);
    const std::string characteristic = normalizeUuid(location.characteristic);
    for (const DiscoveredCharacteristic &entry : found) {
      if (normalizeUuid(entry.characteristic) == characteristic
          && normalizeUuid(entry.service) == service) {
        handles[location.item] = entry.handle;
        break;
      }
    }
  }
  if (!complete(handles, missing)) {
    return false;
  }
  out = handles;
  return true;
}

bool encodeCache(const std::string &firmware,
                 const RicohHandles &handles,
                 std::vector<uint8_t> &out) {
  if (firmware.empty() || firmware.size() > kMaxFirmwareLength) {
    return false;
  }
  out.clear();
  out.push_back(kCacheVersion);
  out.push_back(static_cast<uint8_t>(firmware.size()));
  out.insert(out.end(), firmware.begin(), firmware.end());
  out.push_back(static_cast<uint8_t>(kGattItemCount));
  for (uint16_t handle : handles.handle) {
    out.push_back(static_cast<uint8_t>(handle & 0xFF));
    out.push_back(static_cast<uint8_t>(handle >> 8));
  }
  return true;
}

bool decodeCache(const uint8_t *data, size_t length, std::string &firmware, RicohHandles &handles) {
  if (data == nullptr || length < 2 || data[0] != kCacheVersion) {
    return false;
  }
  const size_t firmwareLength = data[1];
  if (firmwareLength == 0 || firmwareLength > kMaxFirmwareLength) {
    return false;
  }
  size_t pos = 2;
  if (length < pos + firmwareLength + 1) {
    return false;
  }
  std::string readFirmware(reinterpret_cast<const char *>(data + pos), firmwareLength);
  pos += firmwareLength;
  if (data[pos] != kGattItemCount || length != pos + 1 + 2 * kGattItemCount) {
    return false;
  }
  pos += 1;
  RicohHandles readHandles;
  for (uint16_t &handle : readHandles.handle) {
    handle = static_cast<uint16_t>(data[pos] | (data[pos + 1] << 8));
    pos += 2;
  }
  GattItem missing = GattItem::Count;
  if (!complete(readHandles, missing)) {
    return false;
  }
  firmware = std::move(readFirmware);
  handles = readHandles;
  return true;
}

}  // namespace RicohGr3
}  // namespace SnapBadge
