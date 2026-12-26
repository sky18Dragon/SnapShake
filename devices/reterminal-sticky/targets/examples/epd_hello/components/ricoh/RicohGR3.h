/*
 * RicohGR3: the RICOH GR III family (GR III, IIIx, HDF) over Bluetooth (D-106, docs/gr3_plan.md).
 *
 * Shares the link, GATT and feature flows in Ricoh (furble / R-Core-2 provenance there). What
 * differs from the GR IV is in portable/RicohGr3Flow (passkey entry, handle discovery and
 * cache, model check; D-128); this class is its NimBLE side: the security profile, the
 * camera's passkey request and the CameraList driver data the cache lives in.
 * Blocking API: call from the camera control task only.
 */
#pragma once

#include <memory>
#include <string>

#include "Ricoh.h"
#include "portable/CameraRegistry.h"
#include "portable/RicohGr3Flow.h"

namespace SnapBadge {

class RicohGR3: public Ricoh {
 public:
  explicit RicohGR3(const CameraRecord &record);

  // The GR III driver for CameraRegistry (D-102): create, discover (GR III family codes),
  // pair, and the finder's passive RSSI watch (Ricoh::*RssiWatch).
  static const CameraDriver &driver();

  // Pair a camera the driver discovered: waits for the user's passkey while the prompt is
  // armed; nullptr on failure, cancel or another model (reason in the log).
  static std::unique_ptr<Camera> pair(const DiscoveredCamera &found);

 protected:
  // Passkey entry on the badge: KEYBOARD_ONLY, bonding, MITM, secure connections.
  void applySecurity() override;
  // Nothing to display: the camera shows the passkey.
  uint32_t passkey() const override { return 0; }

  // NimBLE task: the camera asks for its passkey.
  void onPassKeyEntry(NimBLEConnInfo &connInfo) override;

 private:
  RicohGr3Flow m_Flow;
};

}  // namespace SnapBadge
