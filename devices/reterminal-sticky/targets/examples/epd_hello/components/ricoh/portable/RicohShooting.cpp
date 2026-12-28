#include "RicohShooting.h"

namespace SnapBadge {
namespace RicohGr4 {

void encodeOperationRequest(OperationCode code,
                            OperationParameter parameter,
                            uint8_t out[kOperationRequestSize]) {
  out[0] = static_cast<uint8_t>(code);
  out[1] = static_cast<uint8_t>(parameter);
}

bool decodeDriveMode(const uint8_t *data, size_t length, DriveMode &out) {
  if (data == nullptr || (length != 1 && length != kDriveModeMaxSize)) {
    return false;
  }
  out = DriveMode {};
  out.driveMode = data[0];
  out.length = static_cast<uint8_t>(length);
  if (length == kDriveModeMaxSize) {
    out.userMode = data[1];
    out.shootingModeOption = data[2];
  }
  return true;
}

size_t encodeDriveMode(const DriveMode &mode, uint8_t out[kDriveModeMaxSize]) {
  out[0] = mode.driveMode;
  if (mode.length != kDriveModeMaxSize) {
    return 1;
  }
  out[1] = mode.userMode;
  out[2] = mode.shootingModeOption;
  return kDriveModeMaxSize;
}

bool decodeCaptureStatus(const uint8_t *data, size_t length, CaptureStatus &out) {
  if (data == nullptr || length < 2) {
    return false;
  }
  out.capturing = data[0] == 1;
  out.countdown = data[1];
  return true;
}

}  // namespace RicohGr4
}  // namespace SnapBadge
