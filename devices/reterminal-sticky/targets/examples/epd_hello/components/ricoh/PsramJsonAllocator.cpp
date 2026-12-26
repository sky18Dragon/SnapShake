/*
 * SnapBadge: ArduinoJson allocator in PSRAM (see PsramJsonAllocator.h).
 */
#include "PsramJsonAllocator.h"

#include "esp_heap_caps.h"

namespace SnapBadge {

namespace {

constexpr uint32_t kPsramCaps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;

}  // namespace

PsramJsonAllocator &PsramJsonAllocator::instance() {
  static PsramJsonAllocator allocator;
  return allocator;
}

void *PsramJsonAllocator::allocate(size_t size) {
  return heap_caps_malloc(size, kPsramCaps);
}

void PsramJsonAllocator::deallocate(void *pointer) {
  heap_caps_free(pointer);
}

void *PsramJsonAllocator::reallocate(void *pointer, size_t newSize) {
  return heap_caps_realloc(pointer, newSize, kPsramCaps);
}

}  // namespace SnapBadge
