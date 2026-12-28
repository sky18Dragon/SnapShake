/*
 * PasskeyPrompt: the 6-digit passkey a camera shows, handed from the user to the pairing
 * (portable, host-tested; D-106 G2, docs/gr3_plan.md 4.1).
 *
 * Three tasks take part and none of them may block on another:
 * - the camera control task runs the pairing: arm() before connecting, then poll take()
 *   while waiting for encryption, inject the passkey it returns, disarm() when done;
 * - the NimBLE host task asks for the passkey from its callback: request(connection);
 * - the app task shows the prompt while wanted() and answers with submit() or cancel().
 * The pairing job holds the control task, so the answer cannot go through its command
 * queue. One atomic word holds state, connection and passkey; every step is a single
 * compare-and-swap, so a late or repeated step from another task is refused, not lost.
 * Brand neutral: any Bluetooth camera that shows a passkey can use it.
 */
#pragma once

#include <atomic>
#include <cstdint>

namespace SnapBadge {

class PasskeyPrompt {
 public:
  static constexpr uint32_t kMaxPasskey = 999999;  // six digits, leading zeros kept

  enum class State : uint8_t {
    Disarmed,   // no pairing running: requests are refused
    Armed,      // pairing, the camera has not asked yet
    Requested,  // the camera asked: show the prompt
    Entered,    // the user answered: the pairing injects it
    Cancelled,  // the user gave up
    Taken,      // injected; waiting for the camera's verdict
  };

  struct Answer {
    State state = State::Disarmed;
    uint16_t connection = 0;
    uint32_t passkey = 0;
  };

  // The one prompt of the badge (one camera link at a time, CLAUDE.md section 4).
  static PasskeyPrompt &shared();

  // Control task.
  void arm();
  void disarm();
  // Entered: returns it and moves to Taken (inject answer.passkey on answer.connection).
  // Otherwise the current state, unchanged.
  Answer take();
  // A pairing failed because the camera refused the injected passkey (a wrong passkey).
  void noteRefused();
  // True once after noteRefused(): the caller words the failure, then it is cleared.
  bool takeRefused();

  // NimBLE task. False if no pairing is waiting for a request (not armed, or asked twice).
  bool request(uint16_t connection);

  // App task.
  bool wanted() const;
  // False unless the prompt is shown and the passkey has at most six digits.
  bool submit(uint32_t passkey);
  // False unless armed or shown.
  bool cancel();

  State state() const;

 private:
  // Packed Answer: state bits 0-7, connection 8-23, passkey 24-55.
  std::atomic<uint64_t> m_Word {0};  // Disarmed
  bool m_Refused = false;            // control task only
};

}  // namespace SnapBadge
