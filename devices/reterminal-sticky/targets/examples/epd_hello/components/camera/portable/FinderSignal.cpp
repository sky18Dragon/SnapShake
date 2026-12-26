/*
 * FinderSignal (see FinderSignal.h).
 */
#include "FinderSignal.h"

namespace SnapBadge {

FinderSignal::Level FinderSignal::levelFor(float averageDbm) {
  if (averageDbm >= kVeryNearDbm) {
    return Level::VeryNear;
  }
  return averageDbm >= kNearDbm ? Level::Near : Level::Far;
}

void FinderSignal::reset() {
  m_Level = Level::NotFound;
  m_Average = 0.0f;
  m_LastSampleMs = 0;
}

void FinderSignal::add(int rssi, uint32_t nowMs) {
  const float sample = static_cast<float>(rssi);
  if (m_Level == Level::NotFound) {
    m_Average = sample;
    m_Level = levelFor(m_Average);
  } else {
    m_Average = kAlpha * sample + (1.0f - kAlpha) * m_Average;
    const Level raw = levelFor(m_Average);
    if (raw > m_Level) {
      m_Level = raw;
    } else if (raw < m_Level) {
      // Down only as far as the average is clearly (kHysteresisDb) below a threshold.
      m_Level = levelFor(m_Average + kHysteresisDb);
    }
  }
  m_LastSampleMs = nowMs;
}

void FinderSignal::update(uint32_t nowMs) {
  if (m_Level != Level::NotFound && nowMs - m_LastSampleMs >= kLostMs) {
    m_Level = Level::NotFound;
  }
}

uint8_t FinderSignal::strength() const {
  if (m_Level == Level::NotFound) {
    return 0;
  }
  const float ratio = (m_Average - kWeakDbm) / (kStrongDbm - kWeakDbm);
  if (ratio <= 0.0f) {
    return 0;
  }
  if (ratio >= 1.0f) {
    return 100;
  }
  return static_cast<uint8_t>(ratio * 100.0f + 0.5f);
}

}  // namespace SnapBadge
