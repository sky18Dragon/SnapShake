/*
 * RICOH GR IV BLE protocol facts (portable, host-tested).
 *
 * Handles, UUIDs and values ported from R-Core-2 (main/config.h,
 * main/camera_protocol_profile.h, main/cameras/gr4/), where they were
 * verified on a real M5Stack StopWatch x GR IV. Shooting / GPS UUIDs come from
 * furble (lib/furble/Ricoh.cpp, MIT).
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace SnapBadge {
namespace RicohGr4 {

// --- Security (R-Core-2 Gr4LegacyPairingStrategy) ---------------------------
constexpr uint32_t kPasskey = 123456;

// --- Fixed ATT handles -------------------------------------------------------
constexpr uint16_t kPowerStateHandle = 0x00EB;
constexpr uint16_t kPowerStateCccdHandle = 0x00EC;
constexpr uint16_t kDateTimeHandle = 0x00F1;  // GR IV Date Time (D-035), read only here
constexpr uint16_t kOperationModeHandle = 0x00F6;
constexpr uint16_t kWlanPowerHandle = 0x0135;
constexpr uint16_t kWlanSsidHandle = 0x0138;
constexpr uint16_t kWlanPassphraseHandle = 0x013A;
constexpr uint16_t kWlanSecurityHandle = 0x013C;
constexpr uint16_t kWlanFrequencyHandle = 0x013E;
constexpr uint16_t kWlanBssidHandle = 0x0140;
// GPS Information characteristic (28F59D60...), read/write. Located on a real
// GR IV by the M1 GATT dump (2026-11-20).
constexpr uint16_t kGpsInfoHandle = 0x0122;
// Camera GEO Tag setting (A36AFDCF..., sint8 0/1, read/write/notify), camera
// service; located by the M1 GATT dump. The camera rejects GPS Information
// writes while it is 0 (ATT application error 0x80).
constexpr uint16_t kGeoTagHandle = 0x00F9;
constexpr uint8_t kGeoTagOn = 0x01;
// Shooting service (located by the M1 GATT dump, 2026-11-20).
constexpr uint16_t kDriveModeHandle = 0x0084;         // B29E6DE3, read/write/notify
constexpr uint16_t kOperationRequestHandle = 0x0099;  // 559644B8, write only
constexpr const char *kCaptureStatusCharUuid = "B5589C08-B5FD-46F5-BE7D-AB1B8C074CAA";  // 0x00B7

// Device Information service, Model Number String (0x2A24): "RICOH GR IV". Located by
// the 2026-11-28 GATT probe (firmware 1.20); read once at pairing (D-087).
constexpr uint16_t kModelNumberHandle = 0x002D;

constexpr uint8_t kWlanOn = 0x01;
constexpr uint8_t kWlanOff = 0x00;

// --- Services / characteristics used for discovery and later features -------
constexpr const char *kInfoServiceUuid = "9A5ED1C5-74CC-4C50-B5B6-66A48E7CCFF1";
constexpr const char *kCameraServiceUuid = "4B445988-CAA0-4DD3-941D-37B4F52ACA86";
constexpr const char *kShootingServiceUuid = "9F00F387-8345-4BBC-8B92-B87B52E3091A";
constexpr const char *kControlServiceUuid = "0F291746-0C80-4726-87A7-3C501FD3B4B6";
// furble calls this "Location Control"; on GR III R-Core-2 uses it as
// "WLAN Network Type". M1 question: is it the characteristic at kWlanPowerHandle?
constexpr const char *kLocationControlServiceUuid = "F37F568F-9071-445D-A938-5441F2E82399";
constexpr const char *kLocationControlCharUuid = "9111CDD0-9F01-45C4-A2D4-E09E8FB0424D";
constexpr const char *kGpsServiceUuid = "84A0DD62-E8AA-4D0F-91DB-819B6724C69E";
constexpr const char *kGpsInfoCharUuid = "28F59D60-8B8E-4FCD-A81F-61BDB46595A9";

// --- Decoded states ----------------------------------------------------------
enum class PowerState : uint8_t { Unknown, On, Off };

enum class OperationMode : uint8_t {
  Capture = 0x00,
  Playback = 0x01,
  BleStartup = 0x02,
  Other = 0x03,
  PowerOffTransfer = 0x04,
  Unknown = 0xFF,
};

PowerState decodePowerState(const uint8_t *data, size_t length);
OperationMode decodeOperationMode(const uint8_t *data, size_t length);
const char *operationModeName(OperationMode mode);

// GR IV policy (R-Core-2 gr4OperationModeAllowsWifi): an unreadable mode does
// not block WLAN (the power-state gate still applies); the two standby modes do.
bool operationModeAllowsWlan(OperationMode mode, bool readSucceeded);

// D-087: name shown for a camera from its Model Number String: up to the first NUL,
// spaces trimmed, without the "RICOH " maker prefix ("RICOH GR IV" -> "GR IV").
// Empty if nothing is left.
std::string modelDisplayName(const uint8_t *data, size_t length);

// Advertising name heuristic used when scanning for a camera (R-Core-2).
bool nameLooksLikeRicoh(const char *name);

}  // namespace RicohGr4
}  // namespace SnapBadge
