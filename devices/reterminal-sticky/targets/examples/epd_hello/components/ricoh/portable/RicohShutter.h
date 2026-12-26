/*
 * RicohShutter: the Bluetooth shutter of a GR IV / GR III (IShutter, D-102); was
 * RicohGR4Shutter, renamed when Ricoh took over the GR IV flows (docs/gr3_plan.md 3.1), and
 * moved to portable on a RicohSession so host tests run it against a fake camera (D-128).
 *
 * Moved from the connection service (D-019, tech plan 6.2): read the drive mode, change it
 * only when the shot needs another one (2 s and 10 s use the camera's own timer), send Start + AF
 * (D-006), take the camera's capture status notification as the receipt, put the drive mode
 * back. A drive mode the link dropped before it was put back is owed to that camera (by
 * address, RAM only) and written back first thing on its next link. The GR III has separate
 * drive mode and operation request characteristics like the GR IV (D-102,
 * docs/gr3_research.md G6, checked on a GR III 1.92 in section 6).
 * Control task only.
 */
#pragma once

#include <cstdint>
#include <functional>

#include "RicohSession.h"
#include "portable/CameraFeatures.h"

namespace SnapBadge {

class RicohShutter: public IShutter {
 public:
  // Tech plan 6.2: no "shot" within 3 s means failure; the selected self-timer runs first.
  static constexpr uint32_t kReceiptMs = 3000;
  static constexpr uint32_t kSelfTimer2sMs = 2000;
  static constexpr uint32_t kSelfTimer10sMs = 10000;
  static constexpr uint32_t kPollMs = 5;

  RicohShutter(RicohSession &session, uint64_t address) : m_Session(session), m_Address(address) {}

  ShotResult shoot(ShotMode mode,
                   const std::function<void()> &onReleasing,
                   const std::function<bool()> &allowed = {}) override;
  bool settleOwed() override;

  // Forget any owed drive mode (host tests: each test starts clean).
  static void clearOwed();

 private:
  // Send Start + AF and follow the capture status notifications until the capture finishes
  // or timerMs + kReceiptMs passes; times relative to the request. False: the request was not
  // accepted.
  bool releaseAndMeasure(uint32_t timerMs, ShotTiming &timing);

  RicohSession &m_Session;
  const uint64_t m_Address;
};

}  // namespace SnapBadge
