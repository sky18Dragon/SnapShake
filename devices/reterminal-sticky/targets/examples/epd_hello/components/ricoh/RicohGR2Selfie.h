/*
 * RicohGR2Selfie: the GR II selfie requests (portable/Gr2SelfieApi, D-104, D-128) on the
 * camera hotspot (GrHttp), JSON documents in PSRAM (PsramJsonAllocator).
 * Not yet run on a GR II (report 4.1: to confirm on the camera). Control task only.
 */
#pragma once

#include "GrHttp.h"
#include "PsramJsonAllocator.h"
#include "portable/Gr2SelfieApi.h"

namespace SnapBadge {

class RicohGR2Selfie: public Gr2SelfieApi {
 public:
  // The base keeps a reference to m_Http only; nothing uses it before it is constructed.
  RicohGR2Selfie() : Gr2SelfieApi(m_Http, &PsramJsonAllocator::instance()) {}

 private:
  GrHttp m_Http;
};

}  // namespace SnapBadge
