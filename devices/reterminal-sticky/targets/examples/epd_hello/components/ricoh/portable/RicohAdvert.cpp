/*
 * RICOH advertising: see RicohAdvert.h.
 */
#include "RicohAdvert.h"

namespace SnapBadge {
namespace RicohAdvert {

namespace {

constexpr size_t kCodeOffset = 4;  // 5F 06 DA 01 MM
constexpr uint8_t kLayoutByte0 = 0xDA;
constexpr uint8_t kLayoutByte1 = 0x01;

}  // namespace

uint8_t modelCode(const uint8_t *data, size_t length) {
  if (data == nullptr || length <= kCodeOffset) {
    return kNoModelCode;
  }
  const uint16_t company = static_cast<uint16_t>(data[0] | (data[1] << 8));
  if (company != kCompanyId || data[2] != kLayoutByte0 || data[3] != kLayoutByte1) {
    return kNoModelCode;
  }
  return data[kCodeOffset];
}

Family family(uint8_t modelCode) {
  switch (modelCode) {
    case kNoModelCode:
      return Family::NoCode;
    case 1:
    case 3:
    case 5:
    case 6:
      return Family::Gr3;
    case 7:
    case 8:
      return Family::Gr4;
    default:
      return Family::Other;
  }
}

bool listedFor(Family driverFamily, uint8_t modelCode) {
  const Family found = family(modelCode);
  return found == Family::NoCode || found == driverFamily;
}

}  // namespace RicohAdvert
}  // namespace SnapBadge
