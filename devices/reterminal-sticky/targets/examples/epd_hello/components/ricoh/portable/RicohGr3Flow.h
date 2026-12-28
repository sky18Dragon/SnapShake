/*
 * RicohGr3Flow: what the GR III family adds to the shared Ricoh flow (portable, D-128;
 * D-106, docs/gr3_plan.md). Moved from RicohGR3 so host tests run it against a fake camera.
 *
 * - pairing: the camera shows a 6-digit passkey and the user types it on the badge, handed
 *   over through PasskeyPrompt (D-106 G2); nobody asking within 7 s, no answer within 30 s
 *   or a cancel ends the pairing;
 * - handles: found by UUID once and cached per camera with its firmware version in the
 *   driver store (D-106 G1); a firmware change or a stale handle discovers again;
 * - only a camera whose model is a GR III is saved (D-106 G3).
 * Log tag RicohGR3. Camera control task only.
 */
#pragma once

#include <cstdint>
#include <string>

#include "RicohHandles.h"
#include "RicohSession.h"
#include "portable/DriverStore.h"
#include "portable/PasskeyPrompt.h"

namespace SnapBadge {

class RicohGr3Flow: public RicohSession::Hooks {
 public:
  // The user's passkey entry (docs/gr3_plan.md 4.1; the camera gives up after about 30 s).
  static constexpr uint32_t kPasskeyEntryTimeoutMs = 30000;
  // D-106 G3: the model name (without "RICOH ") of every GR III family camera starts with this.
  static constexpr const char *kModelPrefix = "GR III";

  // The prompt is armed only while a pairing runs: a passkey request on a reconnect is refused.
  class PromptScope {
   public:
    explicit PromptScope(PasskeyPrompt &prompt) : m_Prompt(prompt) { m_Prompt.arm(); }
    ~PromptScope() { m_Prompt.disarm(); }
    PromptScope(const PromptScope &) = delete;
    PromptScope &operator=(const PromptScope &) = delete;

   private:
    PasskeyPrompt &m_Prompt;
  };

  RicohGr3Flow(RicohSession &session, DriverStore &store, PasskeyPrompt &prompt, uint64_t address)
      : m_Session(session), m_Store(store), m_Prompt(prompt), m_Address(address) {}

  uint32_t pairSecurityWaitMs() const override {
    return kPasskeyEntryTimeoutMs + RicohSession::kPairSecurityWaitMs;
  }
  // Injects the user's passkey; ends on cancel or when nobody answers in time.
  bool securityStep(uint32_t elapsedMs) override;
  // Cached handles if the firmware is unchanged, else discovery (and a new cache).
  bool prepareHandles(bool pairNew) override;
  void staleHandle() override;

  // After a pairing connect: true and the model name if the camera is a GR III; otherwise
  // the link is ended, the bond and the handle cache deleted (not saved, D-106 G3).
  bool confirmModel(std::string &model);
  // After a failed pairing connect: the camera ended the link once our passkey was in, so
  // the passkey was wrong (GR III ends the link at once on a wrong passkey).
  bool passkeyRefused() const { return m_PasskeyInjected && m_Session.securityRejected(); }

 private:
  bool discoverHandles(RicohHandles &out);
  bool readFirmware(std::string &firmware);

  RicohSession &m_Session;
  DriverStore &m_Store;
  PasskeyPrompt &m_Prompt;
  const uint64_t m_Address;
  bool m_PasskeyInjected = false;
};

}  // namespace SnapBadge
