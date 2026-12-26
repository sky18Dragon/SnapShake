// Scene preview reconciliation. Only accept two consecutive, identical, complete
// sets of new JPEG paths. Never fill holes with the last N files on the card.
#pragma once
#include <algorithm>
#include <cstring>
#include "CameraFeatures.h"

namespace SnapBadge {
class PhotoBatch {
 public:
  struct Path {
    char dir[26], file[38];
    bool seen;
    bool operator<(const Path &other) const {
      int d = std::strcmp(dir, other.dir);
      return d ? d < 0 : std::strcmp(file, other.file) < 0;
    }
    bool operator==(const Path &other) const { return !(*this < other) && !(other < *this); }
  };

  // Storage belongs to the caller (PSRAM on device).
  bool begin(ISelfieApi &api, Path *storage, size_t capacity) {
    base = storage;
    count = 0;
    resetConfirmation();
    bool valid = storage != nullptr;
    bool ok = valid && api.listJpegs([&](const auto &dir, const auto &file) {
      if (count == capacity || !copy(dir, file, storage[count]))
        valid = false;
      else
        ++count;
    });
    if (!ok || !valid)
      return false;
    std::sort(base, base + count);
    return std::adjacent_find(base, base + count) == base + count;
  }

  void resetConfirmation() { candidates.clear(); }
  size_t size() const { return count; }
  const std::vector<Path> &photos() const { return candidates; }

  bool confirm(ISelfieApi &api, size_t expected) {
    size_t remaining = count;
    for (size_t i = 0; i < count; ++i)
      base[i].seen = false;
    std::vector<Path> added;
    bool valid = expected > 0;
    const bool ok = api.listJpegs([&](const auto &dir, const auto &file) {
      Path p {};
      if (!valid || !copy(dir, file, p)) {
        valid = false;
        return;
      }
      auto it = std::lower_bound(base, base + count, p);
      if (it != base + count && *it == p) {
        if (it->seen)
          valid = false;
        else {
          it->seen = true;
          --remaining;
        }
      } else if (added.size() >= expected)
        valid = false;
      else
        added.push_back(p);
    });
    std::sort(added.begin(), added.end());
    if (!ok || !valid || remaining || added.size() != expected
        || std::adjacent_find(added.begin(), added.end()) != added.end()) {
      resetConfirmation();
      return false;
    }
    if (added == candidates)
      return true;
    candidates.swap(added);
    return false;
  }

 private:
  static bool copy(const std::string &dir, const std::string &file, Path &out) {
    if (dir.empty() || dir.size() >= sizeof(out.dir) || file.empty()
        || file.size() >= sizeof(out.file))
      return false;
    std::strcpy(out.dir, dir.c_str());
    std::strcpy(out.file, file.c_str());
    out.seen = false;
    return true;
  }
  Path *base = nullptr;
  size_t count = 0;
  std::vector<Path> candidates;
};
}  // namespace SnapBadge
