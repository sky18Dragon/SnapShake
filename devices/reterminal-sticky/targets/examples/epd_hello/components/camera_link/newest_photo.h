/*
 * Waiting for the camera to list a new photo (portable, host-tested).
 *
 * The camera lists a file only after writing it to the card, and answers
 * slowly or not at all meanwhile. So the list has to stay unchanged for a
 * while before it counts as "nothing new", and errors are retried for `limitMs`.
 * A request already under way is not cut short.
 */
#pragma once

#include <portable/CameraFeatures.h>

#include <cstdint>
#include <functional>
#include <string>

namespace snapshake {

constexpr uint32_t kRetryMs = 600;
constexpr uint32_t kUnchangedMs = 6000;

enum class Newest { Found, Unchanged, NoJpeg, Failed, Cancelled };

inline std::string photoName(const SnapBadge::CameraPhoto &photo) {
  return photo.dir.empty() ? photo.file : photo.dir + "/" + photo.file;
}

// A valid list with no JPEG returns true with an empty photo. A transport
// error returns false and cannot by itself justify a "no JPEG" message.
inline Newest waitForNewest(const std::function<bool(SnapBadge::CameraPhoto &)> &readNewest,
                            const std::string &known,
                            uint32_t limitMs,
                            const std::function<uint32_t()> &nowMs,
                            const std::function<void(uint32_t)> &sleepMs,
                            SnapBadge::CameraPhoto &out,
                            const std::function<void()> &waiting = {},
                            const std::function<bool()> &cancelled = {}) {
  const uint32_t start = nowMs();
  bool notified = false;
  Newest previous = Newest::Failed;
  uint32_t stableSince = start;
  while (nowMs() - start < limitMs) {
    if (cancelled && cancelled()) return Newest::Cancelled;
    const auto request = nowMs();
    const bool valid = readNewest(out);
    if (cancelled && cancelled()) return Newest::Cancelled;
    if (valid && !out.file.empty() && photoName(out) != known) return Newest::Found;

    // Require two consistent replies. A slow first request or a stale answer
    // followed by a disconnected camera must not produce a duplicate tone.
    const auto current = !valid ? Newest::Failed : out.file.empty() ? Newest::NoJpeg : Newest::Unchanged;
    if (previous != current) stableSince = request;
    else if (valid && nowMs() - stableSince >= kUnchangedMs) return current;
    previous = current;
    if (nowMs() - start >= limitMs) break;
    if (!notified && waiting) {
      waiting();
      notified = true;
    }
    const uint32_t elapsed = nowMs() - start;
    if (elapsed >= limitMs || limitMs - elapsed <= kRetryMs) break;
    sleepMs(kRetryMs);
  }
  return cancelled && cancelled() ? Newest::Cancelled : Newest::Failed;
}

}  // namespace snapshake
