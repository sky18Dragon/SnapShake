/*
 * RICOH GR image control (filter) names for the screen (portable, host-tested).
 *
 * Ported from R-Core-2 (main/image_control.cpp, imageControlDisplayName; the author's
 * own project): the camera's HTTP effect ids map to the names in the RICOH GR IV
 * Chinese product specification rather than literal translations (影像控制, D-061).
 */
#pragma once

#include <string>

namespace SnapBadge {
namespace RicohGr4 {

// Chinese display name of a GR effect id; unknown ids are returned unchanged.
std::string imageControlName(const std::string &effect);

}  // namespace RicohGr4
}  // namespace SnapBadge
