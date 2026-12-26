/*
 * AsyncHandoff: who frees a request shared by a waiting task and a late callback
 * (portable, host-tested).
 *
 * A GATT request context is waited on by the camera control task and completed by the
 * NimBLE host task; when the wait times out the late callback must free it instead.
 * R-Core-2 used two volatile flags for this, which leaves two windows (code review H-2):
 * the callback reading the context after the waiter freed it, and nobody freeing it when
 * the callback finishes between the waiter's timeout and its "abandoned" mark. Here one
 * atomic state decides: whichever side moves it second owns the request.
 *
 * Callback: write the result, then complete(); free the request if it returns true, and
 * never touch it after complete() otherwise.
 * Waiter: poll done(); when it gives up, abandon(): true means the result arrived after
 * all (the waiter still owns the request, read the result and free it); false means the
 * callback owns it now (never touch it again).
 */
#pragma once

#include <atomic>
#include <cstdint>

namespace SnapBadge {

class AsyncHandoff {
 public:
  // Callback side, exactly once, after the result is written. True: the waiter has given
  // up and the caller of complete() must free the request.
  bool complete();
  // Waiter side: the result is written and may be read.
  bool done() const;
  // Waiter side, once, instead of waiting longer. True: completed meanwhile, the waiter
  // keeps the request; false: the callback frees it.
  bool abandon();

 private:
  enum State : uint8_t { kPending, kDone, kAbandoned };
  std::atomic<uint8_t> m_State {kPending};
};

}  // namespace SnapBadge
