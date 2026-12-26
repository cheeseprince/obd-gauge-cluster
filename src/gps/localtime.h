// localtime.h — UTC <-> civil time, US daylight-saving rule, and the on-screen
// local time string. Pure C++ (no Arduino, no libc time zones); host-tested in
// test/test_localtime.cpp.
#pragma once
#include <stddef.h>
#include <stdint.h>

struct CivilTime {
  int year, month, day;      // month 1..12, day 1..31
  int hour, minute, second;
  int weekday;               // 0 = Sunday (set by fromUnix)
};

// One time zone: standard offset from UTC in minutes, whether US DST applies,
// and the abbreviations shown on screen. Also the record format in tz.bin.
struct TzZone {
  int16_t stdOffsetMin;  // e.g. -480 for Pacific
  uint8_t dstRule;       // 0 = none (Arizona, Hawaii), 1 = US rule
  char stdAbbr[6];       // "PST"
  char dstAbbr[6];       // "PDT"
};

int64_t toUnix(const CivilTime& c);   // weekday ignored
CivilTime fromUnix(int64_t t);

// US rule (since 2007): DST from 02:00 local standard time on the second Sunday
// of March until 02:00 local daylight time on the first Sunday of November.
bool usDstInEffect(int64_t utc, int stdOffsetMin);

// "Wed 12/16 21:30 PST" for the given UTC instant in zone z.
void formatLocal(int64_t utc, const TzZone& z, char* buf, size_t len);
