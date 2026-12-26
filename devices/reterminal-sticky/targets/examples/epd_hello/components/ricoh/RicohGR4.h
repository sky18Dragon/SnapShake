/*
 * RicohGR4: RICOH GR IV over its fixed GATT handles (D-011).
 *
 * Security profile ported from R-Core-2 (main/cameras/gr4/Gr4LegacyPairingStrategy.cpp);
 * verified on the camera in M1 (docs/PLAN.md). The link, GATT and feature flows it was
 * written with are now in Ricoh, which drives them by this model's handle table
 * (RicohGr4::handleTable(), docs/gr3_plan.md 3.1).
 * Blocking API: call from the camera control task only.
 */
#pragma once

#include <memory>

#include "Ricoh.h"
#include "portable/CameraRegistry.h"

namespace SnapBadge {

class RicohGR4: public Ricoh {
 public:
  explicit RicohGR4(const CameraRecord &record);

  // The GR IV driver for CameraRegistry (D-102): create, discover (Ricoh::scanAll), pair, and
  // the finder's passive RSSI watch (Ricoh::*RssiWatch).
  static const CameraDriver &driver();

  // Scan for the nearest GR and pair it; nullptr on failure (reason in the log).
  static std::unique_ptr<Camera> pairNearest();
  // Pair a camera the driver discovered; nullptr on failure (reason in the log).
  static std::unique_ptr<Camera> pair(const DiscoveredCamera &found);

 protected:
  // GR IV legacy security profile: numeric comparison with the fixed passkey 123456.
  void applySecurity() override;
  uint32_t passkey() const override { return RicohGr4::kPasskey; }
};

}  // namespace SnapBadge
