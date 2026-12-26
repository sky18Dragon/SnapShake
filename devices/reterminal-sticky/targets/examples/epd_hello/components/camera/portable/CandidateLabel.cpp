/*
 * CandidateLabel: see CandidateLabel.h.
 */
#include "CandidateLabel.h"

#include <cstdio>

namespace SnapBadge {

std::string cameraCode(uint64_t address) {
  char suffix[5];
  snprintf(suffix, sizeof(suffix), "%04X", static_cast<unsigned>(address & 0xFFFF));
  return suffix;
}

std::string candidateLabel(const std::string &advertisedName, uint64_t address) {
  return advertisedName.empty() ? "未知型号 " + cameraCode(address) : advertisedName;
}

}  // namespace SnapBadge
