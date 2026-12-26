/*
 * Waiting for the camera to list a new photo (portable, host-tested).
 *
 * The camera lists a file only after writing it to the card, and answers
 * slowly or not at all meanwhile. So an unchanged list is read a few times
 * before it counts as "nothing new", and errors are retried for `limitMs`.
 * A request already under way is not cut short.
 */
#pragma once

#include <portable/CameraFeatures.h>

#include <cstdint>
#include <functional>
#include <string>

namespace snapshake {

constexpr uint32_t kRetryMs = 600;
constexpr int kUnchangedReads = 4;       // as SnapBadge selfie_service

enum class Newest { Found, Unchanged, Failed };

inline std::string photoName(const SnapBadge::CameraPhoto &photo) {
  return photo.dir.empty() ? photo.file : photo.dir + "/" + photo.file;
}

inline Newest waitForNewest(SnapBadge::ISelfieApi &api,
                            const std::string &known,
                            uint32_t limitMs,
                            const std::function<uint32_t()> &nowMs,
                            const std::function<void(uint32_t)> &sleepMs,
                            SnapBadge::CameraPhoto &out) {
  const uint32_t start = nowMs();
  int unchanged = 0;
  for (;;) {
    if (api.latestPhoto(out)) {
      if (photoName(out) != known) {
        return Newest::Found;
      }
      if (++unchanged >= kUnchangedReads) {
        return Newest::Unchanged;
      }
    }
    if (nowMs() - start >= limitMs) {
      return unchanged > 0 ? Newest::Unchanged : Newest::Failed;
    }
    sleepMs(kRetryMs);
  }
}

}  // namespace snapshake
