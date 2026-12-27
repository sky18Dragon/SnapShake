/*
 * Newest JPEG in the answer to GET /v1/photos (portable, host-tested).
 *
 * The GR IV always lists every photo: `limit` returns the oldest ones and
 * `after` with a file name is ignored. 2652 photos make 85 KB, close to the
 * 96 KB limit of the SnapBadge parser, which also needs more than 3 s for
 * them. This scan keeps no copy of the names.
 *
 * {"errCode":200, "errMsg":"OK", "dirs":[{"name":"100RICOH", "files":["R0000001.JPG", ...]}, ...]}
 */
#pragma once

#include <portable/CameraFeatures.h>

#include <algorithm>
#include <cctype>
#include <string_view>
#include <utility>

namespace snapshake {

inline bool isJpeg(std::string_view file) {
  constexpr std::string_view kSuffix = ".jpg";
  return file.size() > kSuffix.size()
         && std::equal(kSuffix.begin(), kSuffix.end(), file.end() - kSuffix.size(),
                       [](char want, char got) { return want == std::tolower(static_cast<unsigned char>(got)); });
}

// Position of the quote that ends the string starting at `start`, or npos.
inline size_t endOfString(std::string_view json, size_t start) {
  size_t end = start;
  while (end < json.size() && json[end] != '"') {
    end += json[end] == '\\' ? 2 : 1;
  }
  return end < json.size() ? end : std::string_view::npos;
}

// False without a JPEG or if the text is cut off. The highest folder and file
// name win: the file number restarts in the next folder.
inline bool newestInList(std::string_view json, SnapBadge::CameraPhoto &out, bool *empty = nullptr) {
  if (empty) *empty = false;
  bool dirs = false;
  std::string_view key, dir;
  std::pair<std::string_view, std::string_view> best;  // folder, file
  int depth = 0;
  for (size_t i = 0; i < json.size(); i++) {
    const char c = json[i];
    if (c == '{') {
      dir = {};
    }
    depth += (c == '{' || c == '[') - (c == '}' || c == ']');
    if (c != '"') {
      continue;
    }
    const size_t end = endOfString(json, i + 1);
    if (end == std::string_view::npos) {
      return false;
    }
    const std::string_view text = json.substr(i + 1, end - i - 1);
    i = end;
    const size_t next = json.find_first_not_of(" \t\r\n", end + 1);
    if (next != std::string_view::npos && json[next] == ':') {
      key = text;
      if (depth == 1 && text == "errCode") {
        const auto start = json.find_first_not_of(" \t\r\n", next + 1);
        if (start == std::string_view::npos || json.substr(start, 3) != "200" ||
            json.find_first_of(" \t\r\n,}", start + 3) != start + 3) return false;
      }
      if (depth == 1 && text == "dirs") {
        const auto start = json.find_first_not_of(" \t\r\n", next + 1);
        dirs = start != std::string_view::npos && json[start] == '[';
      }
    } else if (key == "name") {
      dir = text;
    } else if (key == "files" && isJpeg(text)) {
      if (dir.empty()) {
        return false;  // not the known layout
      }
      best = std::max(best, {dir, text});
    }
  }
  if (depth != 0 || !dirs) return false;
  if (best.second.empty()) {
    if (empty) *empty = true;
    return false;
  }
  out.dir = best.first;
  out.file = best.second;
  return true;
}

}  // namespace snapshake
