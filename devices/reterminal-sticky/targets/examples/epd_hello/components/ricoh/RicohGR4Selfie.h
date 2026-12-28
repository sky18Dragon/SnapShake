/*
 * RicohGR4Selfie: the GR IV / GR III selfie requests (portable/Gr4SelfieApi, D-128) on the
 * camera hotspot (GrHttp), JSON documents in PSRAM (PsramJsonAllocator).
 * Control task only.
 */
#pragma once

#include "GrHttp.h"
#include "PsramJsonAllocator.h"
#include "portable/Gr4SelfieApi.h"

namespace SnapBadge {

class RicohGR4Selfie: public Gr4SelfieApi {
 public:
  // The base keeps a reference to m_Http only; nothing uses it before it is constructed.
  RicohGR4Selfie() : Gr4SelfieApi(m_Http, &PsramJsonAllocator::instance()) {}

 private:
  GrHttp m_Http;  // short requests only; the live view stream is the live view service's
};

}  // namespace SnapBadge
