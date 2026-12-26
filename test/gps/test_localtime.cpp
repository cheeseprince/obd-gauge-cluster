// Host tests for src/localtime.* — civil time <-> Unix time, US DST, formatting.
// Expected epochs from GNU date, e.g. `date -u -d '2026-03-08 10:00:00' +%s`.
#include "check.h"
#include "localtime.h"

static CivilTime ct(int y, int mo, int d, int h, int mi, int s) {
  CivilTime c{};
  c.year = y; c.month = mo; c.day = d; c.hour = h; c.minute = mi; c.second = s;
  return c;
}

int main() {
  {  // toUnix / fromUnix against GNU date
    CHECK(toUnix(ct(1970, 1, 1, 0, 0, 0)) == 0);
    CHECK(toUnix(ct(2026, 12, 16, 20, 15, 30)) == 1797452130);
    CHECK(toUnix(ct(2028, 2, 29, 12, 0, 0)) == 1835438400);  // leap day
    const CivilTime c = fromUnix(1797485400);                 // 2026-12-17 05:30:00 UTC
    CHECK(c.year == 2026 && c.month == 12 && c.day == 17 && c.hour == 5 && c.minute == 30);
    CHECK(fromUnix(0).weekday == 4);                          // 1970-01-01 was a Thursday
  }
  {  // US DST instants for Pacific (std -480): starts 2026-03-08 10:00 UTC, ends 2026-11-01 09:00 UTC
    CHECK(!usDstInEffect(1772964000 - 1, -480));
    CHECK(usDstInEffect(1772964000, -480));
    CHECK(usDstInEffect(1793523600 - 1, -480));
    CHECK(!usDstInEffect(1793523600, -480));
    CHECK(!usDstInEffect(1797485400, -480));  // December: standard time
    // Eastern (std -300) switches 3 h earlier in UTC: 07:00.
    CHECK(usDstInEffect(1772964000 - 3 * 3600, -300));
    CHECK(!usDstInEffect(1772964000 - 3 * 3600 - 1, -300));
  }
  {  // localFor + formatLocal: Los Angeles in December -> PST
    const TzZone la{-480, 1, "PST", "PDT"};
    char buf[32];
    formatLocal(1797485400, la, buf, sizeof buf);
    CHECK_STR(buf, "Wed 12/16 21:30 PST");
  }
  {  // New York on July 4th -> EDT (GNU date: "Sat 07/04 12:00 EDT")
    const TzZone ny{-300, 1, "EST", "EDT"};
    char buf[32];
    formatLocal(toUnix(ct(2026, 7, 4, 16, 0, 0)), ny, buf, sizeof buf);
    CHECK_STR(buf, "Sat 07/04 12:00 EDT");
  }
  {  // Arizona never observes DST, even in July
    const TzZone az{-420, 0, "MST", "MST"};
    char buf[32];
    formatLocal(toUnix(ct(2026, 7, 4, 19, 0, 0)), az, buf, sizeof buf);
    CHECK_STR(buf, "Sat 07/04 12:00 MST");
  }
  TEST_MAIN_END();
}
