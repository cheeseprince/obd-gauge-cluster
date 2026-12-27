// gps_policy.cpp — see gps_policy.h.
#include "gps_policy.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "geo.h"
#include "localtime.h"

DateTime gpsLocal(int64_t utc, const GeoLocation& g) {
  const bool dst = g.dst && usDstInEffect(utc, g.tzStd * 60);
  const CivilTime c = fromUnix(utc + (g.tzStd + (dst ? 1 : 0)) * 3600LL);
  DateTime d;
  d.y = c.year;
  d.mon = static_cast<uint8_t>(c.month);
  d.d = static_cast<uint8_t>(c.day);
  d.h = static_cast<uint8_t>(c.hour);
  d.min = static_cast<uint8_t>(c.minute);
  d.s = static_cast<uint8_t>(c.second);
  return d;
}

int64_t wallSeconds(const DateTime& t) {
  CivilTime c{};
  c.year = t.y; c.month = t.mon; c.day = t.d;
  c.hour = t.h; c.minute = t.min; c.second = t.s;
  return toUnix(c);
}

bool clockNeedsSet(bool rtcValid, const DateTime& rtc, const DateTime& want) {
  if (!rtcValid) return true;
  const int64_t diff = wallSeconds(want) - wallSeconds(rtc);
  return diff >= 2 || diff <= -2;
}

bool locationNeedsSave(const GeoLocation& stored, const GeoLocation& now) {
  if (!geoValid(stored)) return true;
  if (stored.tzStd != now.tzStd || stored.dst != now.dst) return true;
  return geo::distanceM(stored.lat, stored.lon, now.lat, now.lon) > 25.0 * geo::kMetersPerMile;
}

namespace {
constexpr double kMiles[kCamRangeCount] = {0.1, 0.25, 0.5, 1.0};
constexpr const char* kImperial[kCamRangeCount] = {"0.1 mi", "0.25 mi", "0.5 mi", "1 mi"};
constexpr const char* kMetric[kCamRangeCount] = {"160 m", "400 m", "800 m", "1.6 km"};
int safe(uint8_t i) { return i < kCamRangeCount ? i : kCamRangeDefault; }
}  // namespace

double camRangeM(uint8_t idx) { return kMiles[safe(idx)] * geo::kMetersPerMile; }
const char* camRangeLabel(uint8_t idx, bool metric) { return (metric ? kMetric : kImperial)[safe(idx)]; }
uint8_t nextCamRange(uint8_t idx) { return idx + 1 < kCamRangeCount ? static_cast<uint8_t>(idx + 1) : 0; }

bool cameraAskDue(int64_t now, int64_t downloaded, int64_t checked, int64_t asked) {
  constexpr int64_t kDay = 86400;
  if (downloaded <= 0) return false;
  return now - std::max(downloaded, checked) > 30 * kDay && now - asked >= kDay;
}

bool cameraListPlausible(uint32_t fresh, uint32_t current) {
  return fresh >= 50000 && fresh >= current - current / 5;
}

int64_t parseHttpDate(const char* s) {
  static const char kMonths[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
  char mon[4] = "";
  CivilTime c{};
  if (std::sscanf(s, "%*3s, %d %3s %d %d:%d:%d", &c.day, mon, &c.year, &c.hour, &c.minute, &c.second) != 6) return 0;
  const char* m = std::strlen(mon) == 3 ? std::strstr(kMonths, mon) : nullptr;
  if (!m || (m - kMonths) % 3 || c.year < 2024 || c.day < 1 || c.day > 31) return 0;
  c.month = static_cast<int>((m - kMonths) / 3) + 1;
  return toUnix(c);
}
