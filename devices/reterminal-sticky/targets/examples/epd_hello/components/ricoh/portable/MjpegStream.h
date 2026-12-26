/*
 * MjpegStream: splits the GR live view byte stream into JPEG frames (portable, host-tested).
 *
 * Ported from R-Core-2 (main/mjpeg_stream.{h,cpp}): a frame starts at SOI (FF D8) and
 * ends at EOI (FF D9); multipart boundaries and headers between frames are skipped.
 * SnapBadge change: the destination buffer can be swapped from the frame callback
 * (setBuffer), so the receiver can hand a finished frame to the decoder and keep
 * parsing into another buffer without copying.
 */
#pragma once

#include <cstddef>
#include <cstdint>

namespace SnapBadge {

class MjpegStream {
 public:
  // Frames shorter than this are treated as noise and dropped (R-Core-2).
  static constexpr size_t kMinFrameBytes = 20;

  // Called for every complete frame. data points into the current buffer and stays
  // valid until that buffer is written again; the callback may call setBuffer().
  using FrameCallback = void (*)(const uint8_t *data, size_t length, void *user);

  bool begin(uint8_t *buffer, size_t capacity, FrameCallback callback, void *user);
  // Use another buffer from the next frame on (call between frames, e.g. from the callback).
  void setBuffer(uint8_t *buffer, size_t capacity);
  // Forget any partial frame (e.g. after reconnecting the stream).
  void reset();
  // Feed received bytes; returns the number of frames completed by this call.
  size_t process(const uint8_t *data, size_t length);

  uint32_t frames() const { return m_Frames; }
  uint32_t droppedFrames() const { return m_DroppedFrames; }

 private:
  enum class State : uint8_t { SeekingSoi, InFrame };

  void startFrame();
  void appendByte(uint8_t value);
  void finishFrame();
  void dropFrame();

  uint8_t *m_Buffer = nullptr;
  size_t m_Capacity = 0;
  size_t m_Length = 0;
  FrameCallback m_Callback = nullptr;
  void *m_User = nullptr;
  State m_State = State::SeekingSoi;
  uint8_t m_Previous = 0;
  bool m_HavePrevious = false;
  bool m_Overflow = false;
  uint32_t m_Frames = 0;
  uint32_t m_DroppedFrames = 0;
};

}  // namespace SnapBadge
