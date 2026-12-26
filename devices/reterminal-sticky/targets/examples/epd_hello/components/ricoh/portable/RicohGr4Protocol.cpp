#include "RicohGr4Protocol.h"

#include <cctype>
#include <string>

namespace SnapBadge {
namespace RicohGr4 {

PowerState decodePowerState(const uint8_t *data, size_t length) {
  if (data == nullptr || length == 0) {
    return PowerState::Unknown;
  }
  switch (data[0]) {
    case 0x01:
      return PowerState::On;
    case 0x00:
      return PowerState::Off;
    default:
      return PowerState::Unknown;
  }
}

OperationMode decodeOperationMode(const uint8_t *data, size_t length) {
  if (data == nullptr || length == 0 || data[0] > 0x04) {
    return OperationMode::Unknown;
  }
  return static_cast<OperationMode>(data[0]);
}

const char *operationModeName(OperationMode mode) {
  switch (mode) {
    case OperationMode::Capture:
      return "CAPTURE";
    case OperationMode::Playback:
      return "PLAYBACK";
    case OperationMode::BleStartup:
      return "BLE_STARTUP";
    case OperationMode::Other:
      return "OTHER";
    case OperationMode::PowerOffTransfer:
      return "POWER_OFF_TRANSFER";
    case OperationMode::Unknown:
      break;
  }
  return "UNKNOWN";
}

bool operationModeAllowsWlan(OperationMode mode, bool readSucceeded) {
  return !readSucceeded
         || (mode != OperationMode::BleStartup && mode != OperationMode::PowerOffTransfer);
}

std::string modelDisplayName(const uint8_t *data, size_t length) {
  static constexpr char kMakerPrefix[] = "RICOH ";
  if (data == nullptr) {
    return std::string();
  }
  std::string text;
  for (size_t i = 0; i < length && data[i] != 0; ++i) {
    text.push_back(static_cast<char>(data[i]));
  }
  const size_t first = text.find_first_not_of(' ');
  if (first == std::string::npos) {
    return std::string();
  }
  text = text.substr(first, text.find_last_not_of(' ') - first + 1);
  if (text.rfind(kMakerPrefix, 0) == 0 && text.size() > sizeof(kMakerPrefix) - 1) {
    text = text.substr(sizeof(kMakerPrefix) - 1);
  }
  return text;
}

bool nameLooksLikeRicoh(const char *name) {
  if (name == nullptr) {
    return false;
  }
  std::string upper(name);
  for (char &c : upper) {
    c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  }
  return upper == "GR" || upper.rfind("GR_", 0) == 0 || upper.find("RICOH") != std::string::npos
         || upper.find("PENTAX") != std::string::npos || upper.find("GR ") != std::string::npos
         || upper.find("GRIII") != std::string::npos || upper.find("GR III") != std::string::npos;
}

}  // namespace RicohGr4
}  // namespace SnapBadge
