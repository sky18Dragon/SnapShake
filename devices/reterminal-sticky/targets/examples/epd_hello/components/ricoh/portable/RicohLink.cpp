/*
 * RicohLink: see RicohLink.h (D-128).
 */
#include "RicohLink.h"

#include <cstdarg>
#include <cstdio>

namespace SnapBadge {

namespace {

constexpr size_t kLineMax = 256;
constexpr size_t kHexPerLine = 16;

}  // namespace

void logf(RicohLink &link, RicohLink::Level level, const char *tag, const char *format, ...) {
  char line[kLineMax];
  va_list args;
  va_start(args, format);
  vsnprintf(line, sizeof(line), format, args);
  va_end(args);
  link.log(level, tag, line);
}

void logHex(RicohLink &link, const char *tag, const uint8_t *data, size_t length) {
  for (size_t offset = 0; offset < length; offset += kHexPerLine) {
    char line[kHexPerLine * 3 + 1] = {};
    size_t used = 0;
    for (size_t i = offset; i < length && i < offset + kHexPerLine; ++i) {
      used += static_cast<size_t>(
          snprintf(line + used, sizeof(line) - used, i == offset ? "%02x" : " %02x", data[i]));
    }
    link.log(RicohLink::Level::Info, tag, line);
  }
}

}  // namespace SnapBadge
