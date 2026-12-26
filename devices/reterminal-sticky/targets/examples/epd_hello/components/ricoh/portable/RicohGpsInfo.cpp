#include "RicohGpsInfo.h"

#include <cstring>

namespace SnapBadge {
namespace RicohGr4 {

namespace {

void putDoubleBe(uint8_t *dst, double value) {
  uint64_t bits = 0;
  std::memcpy(&bits, &value, sizeof(bits));
  for (int i = 7; i >= 0; --i) {
    dst[7 - i] = static_cast<uint8_t>(bits >> (8 * i));
  }
}

double getDoubleBe(const uint8_t *src) {
  uint64_t bits = 0;
  for (int i = 0; i < 8; ++i) {
    bits = (bits << 8) | src[i];
  }
  double value = 0;
  std::memcpy(&value, &bits, sizeof(value));
  return value;
}

bool isLeapYear(uint16_t year) {
  return (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0);
}

uint8_t daysInMonth(uint16_t year, uint8_t month) {
  static constexpr uint8_t kDays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  if (month < 1 || month > 12) {
    return 0;
  }
  return (month == 2 && isLeapYear(year)) ? 29 : kDays[month - 1];
}

}  // namespace

bool UtcTime::isValid() const {
  // Narrower than the protocol range (1582-9999): a year outside 2000-2099 means
  // the clock was never set (the unset StopWatch RTC reads 2112), so reject it.
  return year >= 2000 && year <= 2099 && day >= 1 && day <= daysInMonth(year, month) && hour < 24
         && minute < 60 && second < 60;
}

bool encodeGpsInfo(const GeoPoint &point, const UtcTime &time, GpsInfoPayload &out) {
  if (!point.isValid() || !time.isValid()) {
    return false;
  }
  GpsInfoPayload p {};
  putDoubleBe(&p[0], point.latitude);
  putDoubleBe(&p[8], point.longitude);
  putDoubleBe(&p[16], point.altitude);
  p[24] = static_cast<uint8_t>(time.year & 0xFF);
  p[25] = static_cast<uint8_t>(time.year >> 8);
  p[26] = time.month;
  p[27] = time.day;
  p[28] = time.hour;
  p[29] = time.minute;
  p[30] = time.second;
  p[31] = kDatumWgs84;
  out = p;
  return true;
}

bool decodeGpsInfo(const uint8_t *data,
                   size_t length,
                   GeoPoint &point,
                   UtcTime &time,
                   uint8_t &datum) {
  if (data == nullptr || length != kGpsInfoSize) {
    return false;
  }
  point.latitude = getDoubleBe(&data[0]);
  point.longitude = getDoubleBe(&data[8]);
  point.altitude = getDoubleBe(&data[16]);
  time.year = static_cast<uint16_t>(data[24] | (data[25] << 8));
  time.month = data[26];
  time.day = data[27];
  time.hour = data[28];
  time.minute = data[29];
  time.second = data[30];
  datum = data[31];
  return true;
}

}  // namespace RicohGr4
}  // namespace SnapBadge
