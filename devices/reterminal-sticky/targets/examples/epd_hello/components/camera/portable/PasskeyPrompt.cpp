/*
 * PasskeyPrompt: see PasskeyPrompt.h.
 */
#include "PasskeyPrompt.h"

namespace SnapBadge {

namespace {

using State = PasskeyPrompt::State;
using Answer = PasskeyPrompt::Answer;

constexpr unsigned kConnectionShift = 8;
constexpr unsigned kPasskeyShift = 24;

uint64_t pack(const Answer &a) {
  return static_cast<uint64_t>(a.state) | (static_cast<uint64_t>(a.connection) << kConnectionShift)
         | (static_cast<uint64_t>(a.passkey) << kPasskeyShift);
}

Answer unpack(uint64_t word) {
  Answer a;
  a.state = static_cast<State>(word & 0xFF);
  a.connection = static_cast<uint16_t>((word >> kConnectionShift) & 0xFFFF);
  a.passkey = static_cast<uint32_t>(word >> kPasskeyShift);
  return a;
}

// One step: if the current state is one `allowed` accepts, replace the word with
// `next(current)`. Returns the state seen and whether the step was taken.
template <typename Allowed, typename Next>
bool step(std::atomic<uint64_t> &word, Allowed allowed, Next next, Answer *seen = nullptr) {
  uint64_t current = word.load(std::memory_order_acquire);
  for (;;) {
    const Answer a = unpack(current);
    if (seen != nullptr) {
      *seen = a;
    }
    if (!allowed(a.state)) {
      return false;
    }
    if (word.compare_exchange_weak(current, pack(next(a)), std::memory_order_acq_rel,
                                   std::memory_order_acquire)) {
      return true;
    }
  }
}

}  // namespace

PasskeyPrompt &PasskeyPrompt::shared() {
  static PasskeyPrompt prompt;
  return prompt;
}

void PasskeyPrompt::arm() {
  m_Word.store(pack(Answer {State::Armed, 0, 0}), std::memory_order_release);
}

void PasskeyPrompt::disarm() {
  m_Word.store(pack(Answer {}), std::memory_order_release);
}

void PasskeyPrompt::noteRefused() {
  m_Refused = true;
}

bool PasskeyPrompt::takeRefused() {
  const bool refused = m_Refused;
  m_Refused = false;
  return refused;
}

PasskeyPrompt::Answer PasskeyPrompt::take() {
  // Entered: moved to Taken, and `seen` still holds Entered with the passkey. Otherwise
  // `seen` is the current state.
  Answer seen;
  step(
      m_Word, [](State s) { return s == State::Entered; },
      [](Answer a) {
        a.state = State::Taken;
        return a;
      },
      &seen);
  return seen;
}

bool PasskeyPrompt::request(uint16_t connection) {
  return step(
      m_Word, [](State s) { return s == State::Armed; },
      [connection](Answer) { return Answer {State::Requested, connection, 0}; });
}

bool PasskeyPrompt::wanted() const {
  return state() == State::Requested;
}

bool PasskeyPrompt::submit(uint32_t passkey) {
  if (passkey > kMaxPasskey) {
    return false;
  }
  return step(
      m_Word, [](State s) { return s == State::Requested; },
      [passkey](Answer a) {
        a.state = State::Entered;
        a.passkey = passkey;
        return a;
      });
}

bool PasskeyPrompt::cancel() {
  return step(
      m_Word, [](State s) { return s == State::Armed || s == State::Requested; },
      [](Answer a) {
        a.state = State::Cancelled;
        a.passkey = 0;
        return a;
      });
}

PasskeyPrompt::State PasskeyPrompt::state() const {
  return unpack(m_Word.load(std::memory_order_acquire)).state;
}

}  // namespace SnapBadge
