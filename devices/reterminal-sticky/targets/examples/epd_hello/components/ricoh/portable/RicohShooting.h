/*
 * RICOH shooting service payloads (portable, host-tested).
 *
 * Field definitions from dm-zharov/ricoh-gr-bluetooth-api (Unlicense):
 *   shooting/operation_request.md  559644B8  [OperationCode, Parameter]
 *   shooting/drive_mode.md         B29E6DE3  [DriveMode, UserMode, ShootingModeOption]
 *   shooting/capture_status.md     B5589C08  [Capturing, Countdown, Still, Movie, ...]
 * furble writes a single "ShootingFlavor" byte to B29E6DE3; per the protocol doc
 * it is the camera's drive-mode *setting*, so SnapBadge restores it after use.
 * A real GR IV returns only 1 byte for it (M1, 2026-11-20) while the doc lists 3,
 * so the value is written back with the length it was read with.
 */
#pragma once

#include <cstddef>
#include <cstdint>

namespace SnapBadge {
namespace RicohGr4 {

enum class OperationCode : uint8_t { Nop = 0, Start = 1, Stop = 2 };
enum class OperationParameter : uint8_t { NoAf = 0, Af = 1, GreenButton = 2 };

constexpr size_t kOperationRequestSize = 2;
void encodeOperationRequest(OperationCode code,
                            OperationParameter parameter,
                            uint8_t out[kOperationRequestSize]);

// Drive mode values used by SnapBadge (subset of the protocol table).
constexpr uint8_t kDriveSingle = 0;
constexpr uint8_t kDriveSingleSelf10s = 1;
constexpr uint8_t kDriveSingleSelf2s = 2;

struct DriveMode {
  uint8_t driveMode = 0;
  uint8_t userMode = 0;            // only present when length == 3
  uint8_t shootingModeOption = 0;  // only present when length == 3
  uint8_t length = 1;              // bytes the camera reported (1 on GR IV, 3 per doc)
};
constexpr size_t kDriveModeMaxSize = 3;
bool decodeDriveMode(const uint8_t *data, size_t length, DriveMode &out);
// Writes `mode.length` bytes into `out` and returns that length.
size_t encodeDriveMode(const DriveMode &mode, uint8_t out[kDriveModeMaxSize]);

struct CaptureStatus {
  bool capturing = false;  // byte 0: 1 = capture in progress
  uint8_t countdown = 0;   // byte 1: 0 none, 1 self-timer, 2 waiting for specified time
};
bool decodeCaptureStatus(const uint8_t *data, size_t length, CaptureStatus &out);

}  // namespace RicohGr4
}  // namespace SnapBadge
