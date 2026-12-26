// gps_policy.cpp — see gps_policy.h.
#include "gps_policy.h"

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

static int64_t wallSeconds(const DateTime& t) {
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
