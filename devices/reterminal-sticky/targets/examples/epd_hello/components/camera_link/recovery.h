#pragma once
#include "camera_link.h"

namespace snapshake {
// Only the saved camera is eligible. Leave room for the driver's 6 s
// direct connection and 3 s diagnostic probe within the fetch budget.
template<class Connect, class Scan, class Left, class Cancel>
camera_link_result_t reconnect(Connect attempt, Scan scanSaved, Left left, Cancel cancel) {
  if (cancel()) return CAMERA_LINK_CANCELLED;
  auto result = attempt();
  if (result == CAMERA_LINK_NOT_FOUND) {
    for (int i = 0; i < 6 && left() >= 9500; ++i) {
      if (cancel()) return CAMERA_LINK_CANCELLED;
      if (!scanSaved(500)) continue;
      if (cancel()) return CAMERA_LINK_CANCELLED;
      if (left() >= 9000) result = attempt();
      break;
    }
  }
  return cancel() ? CAMERA_LINK_CANCELLED : result;
}

template<class Disable, class ReadOff, class Disconnect, class Delay>
bool closeHotspot(Disable disable, ReadOff readOff, Disconnect disconnect, Delay delay) {
  for (int i = 0; i < 3; ++i) {
    if (disable()) {
      for (int poll = 0; poll < 3; ++poll) {
        if (readOff()) return true;
        if (poll < 2) delay(150);
      }
    }
    disconnect();
  }
  return false;
}
}  // namespace snapshake
