/*
 * Join and leave the camera hotspot. Ported from SnapBadge-JS cde9421
 * (main/services/connection/wifi_station), without the live view parts.
 * The passphrase is kept in RAM only and wiped from the driver on leaving.
 */
#pragma once

#include <portable/WlanCredentials.h>

#include <cstdint>

namespace snapshake::hotspot {

// Blocks for up to about limitMs. On failure everything is released again.
bool join(const SnapBadge::WlanCredentials &credentials, uint32_t limitMs, bool (*cancelled)());
// Leave, wipe the credentials and stop the radio. Safe without a join.
void leave();

}  // namespace snapshake::hotspot
