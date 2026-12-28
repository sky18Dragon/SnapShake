/*
 * MjpegStream: see MjpegStream.h. Ported from R-Core-2 (main/mjpeg_stream.cpp).
 */
#include "MjpegStream.h"

namespace SnapBadge {

namespace {
constexpr uint8_t kMarkerPrefix = 0xFF;
constexpr uint8_t kSoi = 0xD8;
constexpr uint8_t kEoi = 0xD9;
}  // namespace

bool MjpegStream::begin(uint8_t *buffer, size_t capacity, FrameCallback callback, void *user) {
  m_Frames = 0;
  m_DroppedFrames = 0;
  m_Callback = callback;
  m_User = user;
  setBuffer(buffer, capacity);
  reset();
  return m_Buffer != nullptr && m_Callback != nullptr;
}

void MjpegStream::setBuffer(uint8_t *buffer, size_t capacity) {
  if (buffer == nullptr || capacity < kMinFrameBytes) {
    m_Buffer = nullptr;
    m_Capacity = 0;
    return;
  }
  m_Buffer = buffer;
  m_Capacity = capacity;
}

void MjpegStream::reset() {
  m_Length = 0;
  m_State = State::SeekingSoi;
  m_Previous = 0;
  m_HavePrevious = false;
  m_Overflow = false;
}

size_t MjpegStream::process(const uint8_t *data, size_t length) {
  if (data == nullptr || length == 0 || m_Buffer == nullptr || m_Callback == nullptr) {
    return 0;
  }

  const uint32_t before = m_Frames;
  for (size_t i = 0; i < length; ++i) {
    const uint8_t value = data[i];
    const bool sawMarker = m_HavePrevious && m_Previous == kMarkerPrefix;

    if (m_State == State::SeekingSoi) {
      if (sawMarker && value == kSoi) {
        startFrame();
      }
    } else {
      appendByte(value);
      if (sawMarker && value == kEoi) {
        finishFrame();
      }
    }

    m_Previous = value;
    m_HavePrevious = true;
  }
  return m_Frames - before;
}

void MjpegStream::startFrame() {
  m_State = State::InFrame;
  m_Length = 0;
  m_Overflow = false;
  appendByte(kMarkerPrefix);
  appendByte(kSoi);
}

void MjpegStream::appendByte(uint8_t value) {
  if (m_Overflow) {
    return;
  }
  if (m_Length >= m_Capacity) {
    m_Overflow = true;
    return;
  }
  m_Buffer[m_Length++] = value;
}

void MjpegStream::finishFrame() {
  if (m_Overflow || m_Length < kMinFrameBytes) {
    dropFrame();
    return;
  }
  const size_t length = m_Length;
  m_State = State::SeekingSoi;
  m_Length = 0;
  m_Overflow = false;
  ++m_Frames;
  // Last: the callback may redirect the next frame with setBuffer().
  m_Callback(m_Buffer, length, m_User);
}

void MjpegStream::dropFrame() {
  ++m_DroppedFrames;
  m_State = State::SeekingSoi;
  m_Length = 0;
  m_Overflow = false;
}

}  // namespace SnapBadge
