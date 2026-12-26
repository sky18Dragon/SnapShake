/*
 * SnapBadge: ArduinoJson allocator that keeps parsed documents in PSRAM.
 *
 * A parsed document is many small blocks (one per string); malloc() puts blocks under
 * CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL in internal RAM first. The /v1/photos list has one
 * string per file on the card and drained internal RAM to about 2 KB on every parse during the
 * live view (Wi-Fi and the live view tasks need it then).
 */
#pragma once

#include <ArduinoJson.h>

namespace SnapBadge {

class PsramJsonAllocator: public ArduinoJson::Allocator {
 public:
  static PsramJsonAllocator &instance();

  void *allocate(size_t size) override;
  void deallocate(void *pointer) override;
  void *reallocate(void *pointer, size_t newSize) override;
};

}  // namespace SnapBadge
