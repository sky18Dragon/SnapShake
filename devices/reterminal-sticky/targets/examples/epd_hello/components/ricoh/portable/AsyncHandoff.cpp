/*
 * AsyncHandoff: see AsyncHandoff.h.
 */
#include "AsyncHandoff.h"

namespace SnapBadge {

bool AsyncHandoff::complete() {
  // Release: the result written before is visible to a waiter that sees kDone.
  return m_State.exchange(kDone, std::memory_order_acq_rel) == kAbandoned;
}

bool AsyncHandoff::done() const {
  return m_State.load(std::memory_order_acquire) == kDone;
}

bool AsyncHandoff::abandon() {
  uint8_t expected = kPending;
  if (m_State.compare_exchange_strong(expected, kAbandoned, std::memory_order_acq_rel,
                                      std::memory_order_acquire)) {
    return false;  // still pending: the callback frees the request
  }
  return expected == kDone;  // completed just now: the result is visible (acquire)
}

}  // namespace SnapBadge
