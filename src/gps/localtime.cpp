// localtime.cpp — see localtime.h.
#include "localtime.h"

#include <cstdio>

namespace {

// Days since 1970-01-01 for a proleptic Gregorian date (Howard Hinnant's
// days_from_civil algorithm; valid for any year this device will see).
int64_t daysFromCivil(int y, int m, int d) {
  y -= m <= 2;
  const int64_t era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + static_cast<int64_t>(doe) - 719468;
}

// Day of month of the nth (1-based) Sunday of a month.
int nthSunday(int year, int month, int n) {
  const int64_t first = daysFromCivil(year, month, 1);
  const int wd = static_cast<int>(((first % 7) + 7 + 4) % 7);  // 1970-01-01 was Thursday (4)
  return 1 + (7 - wd) % 7 + 7 * (n - 1);
}

}  // namespace

int64_t toUnix(const CivilTime& c) {
  return daysFromCivil(c.year, c.month, c.day) * 86400 + c.hour * 3600 + c.minute * 60 + c.second;
}

CivilTime fromUnix(int64_t t) {
  int64_t days = t / 86400;
  int64_t secs = t % 86400;
  if (secs < 0) { secs += 86400; --days; }
  // civil_from_days (inverse of daysFromCivil).
  const int64_t z = days + 719468;
  const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
  const unsigned doe = static_cast<unsigned>(z - era * 146097);
  const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const unsigned mp = (5 * doy + 2) / 153;
  CivilTime c{};
  c.day = static_cast<int>(doy - (153 * mp + 2) / 5 + 1);
  c.month = static_cast<int>(mp < 10 ? mp + 3 : mp - 9);
  c.year = static_cast<int>(yoe + era * 400 + (c.month <= 2));
  c.hour = static_cast<int>(secs / 3600);
  c.minute = static_cast<int>(secs / 60 % 60);
  c.second = static_cast<int>(secs % 60);
  c.weekday = static_cast<int>(((days % 7) + 7 + 4) % 7);
  return c;
}

bool usDstInEffect(int64_t utc, int stdOffsetMin) {
  const int64_t offset = static_cast<int64_t>(stdOffsetMin) * 60;
  const int year = fromUnix(utc + offset).year;  // the local year
  // Start: 02:00 local standard time. End: 02:00 local daylight = 01:00 standard.
  const int64_t start = daysFromCivil(year, 3, nthSunday(year, 3, 2)) * 86400 + 2 * 3600 - offset;
  const int64_t end = daysFromCivil(year, 11, nthSunday(year, 11, 1)) * 86400 + 1 * 3600 - offset;
  return utc >= start && utc < end;
}

void formatLocal(int64_t utc, const TzZone& z, char* buf, size_t len) {
  static const char* kDays[7] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
  const bool dst = z.dstRule == 1 && usDstInEffect(utc, z.stdOffsetMin);
  const int64_t local = utc + (static_cast<int64_t>(z.stdOffsetMin) + (dst ? 60 : 0)) * 60;
  const CivilTime c = fromUnix(local);
  std::snprintf(buf, len, "%s %02d/%02d %02d:%02d %s", kDays[c.weekday], c.month, c.day, c.hour,
                c.minute, dst ? z.dstAbbr : z.stdAbbr);
}
