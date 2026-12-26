/*
 * CandidateLabel: how the add-camera list names a camera found by a scan (portable, D-128;
 * moved from the connection service, D-106 补记).
 *
 * A camera advertising no name may be another model (D-106 G3 lists cameras without a model
 * code), so it is named by its address, not by the model searched for: "未知型号 " and the
 * low 16 bits of the address as four uppercase hex digits.
 */
#pragma once

#include <cstdint>
#include <string>

namespace SnapBadge {

// Last four hex digits of a saved or discovered camera's address, including leading zeros.
std::string cameraCode(uint64_t address);

std::string candidateLabel(const std::string &advertisedName, uint64_t address);

}  // namespace SnapBadge
