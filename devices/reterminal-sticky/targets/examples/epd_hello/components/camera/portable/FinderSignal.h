/*
 * FinderSignal: camera finder signal smoothing and levels (portable, host-tested).
 *
 * Tech plan 6.4 and D-036: RSSI samples are smoothed with an exponential moving
 * average and mapped to four levels, VeryNear / Near / Far / NotFound. Going down a
 * level needs the average kHysteresisDb below that level's threshold, so the level
 * does not flip back and forth around a threshold. No sample for kLostMs means
 * NotFound; the next sample starts a fresh average.
 * Thresholds from the M3 static calibration (2026-11-21, GR IV advertising): 1 m
 * median -60 to -65 dBm, 3 m -71 to -75, 5-6 m -79 to -94. Replaying that log:
 * 1 m shows VeryNear 85 % of samples, 3 m Near 100 %, 5-6 m Far 93 %.
 */
#pragma once

#include <cstdint>

namespace SnapBadge {

class FinderSignal {
 public:
  enum class Level : uint8_t { NotFound, Far, Near, VeryNear };

  static constexpr float kAlpha = 0.3f;          // EMA weight of a new sample
  static constexpr float kVeryNearDbm = -66.0f;  // average at or above: VeryNear
  static constexpr float kNearDbm = -80.0f;      // average at or above: Near, below: Far
  static constexpr float kHysteresisDb = 3.0f;
  static constexpr uint32_t kLostMs = 3000;  // tech plan 6.4: 3 s without a sample
  // Ring display range: kWeakDbm -> 0 %, kStrongDbm -> 100 %.
  static constexpr float kWeakDbm = -100.0f;
  static constexpr float kStrongDbm = -45.0f;

  void reset();
  // A sample heard at nowMs.
  void add(int rssi, uint32_t nowMs);
  // Advance time without a sample: NotFound once kLostMs passed since the last one.
  void update(uint32_t nowMs);

  Level level() const { return m_Level; }
  bool heard() const { return m_Level != Level::NotFound; }
  float average() const { return m_Average; }
  // 0..100 for the ring; 0 when not found.
  uint8_t strength() const;

 private:
  static Level levelFor(float averageDbm);

  Level m_Level = Level::NotFound;
  float m_Average = 0.0f;
  uint32_t m_LastSampleMs = 0;
};

}  // namespace SnapBadge
