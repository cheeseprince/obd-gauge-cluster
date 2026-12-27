// Host tests for src/gps/gps_policy.* — when GPS data may change the clock or
// the stored location.
#include "check.h"
#include "gps_policy.h"

static GeoLocation geo(float lat, float lon, int tz, bool dst = true) {
  GeoLocation g;
  g.lat = lat; g.lon = lon; g.tzStd = tz; g.dst = dst;
  return g;
}

int main() {
  const GeoLocation la = geo(34.05f, -118.24f, -8);
  {  // gpsLocal: winter and summer (epochs from GNU date, see test_localtime)
    DateTime d = gpsLocal(1797485400, la);                 // 2026-12-17 05:30 UTC
    CHECK(d.y == 2026 && d.mon == 12 && d.d == 16 && d.h == 21 && d.min == 30);
    d = gpsLocal(1783000000, la);                          // 2026-07-02 13:46:40 UTC
    CHECK(d.mon == 7 && d.d == 2 && d.h == 6 && d.min == 46 && d.s == 40);   // PDT
  }
  {  // Arizona: no DST in July
    const DateTime d = gpsLocal(1783000000, geo(33.4f, -112.1f, -7, false));
    CHECK(d.h == 6 && d.min == 46);                        // MST, same as PDT
  }
  {  // the repeated hour in November is exact (2026-11-01 09:00 UTC = 01:00 PST)
    CHECK(gpsLocal(1793523600 - 1, la).h == 1);            // 01:59:59 PDT
    CHECK(gpsLocal(1793523600, la).h == 1);                // 01:00:00 PST
    CHECK(gpsLocal(1793523600 + 3600, la).h == 2);
  }
  {  // clockNeedsSet: only for an invalid clock or a drift of 2 s or more
    DateTime a{2026, 12, 23, 23, 59, 59}, b{2026, 12, 24, 0, 0, 0};
    CHECK(!clockNeedsSet(true, a, a));
    CHECK(!clockNeedsSet(true, a, b));                     // 1 s, across midnight
    b.s = 1;
    CHECK(clockNeedsSet(true, a, b));                      // 2 s
    CHECK(clockNeedsSet(true, b, a));                      // and backwards
    CHECK(clockNeedsSet(false, a, a));                     // clock never valid
  }
  {  // locationNeedsSave: unset, moved about 25 miles, or a different time zone
    GeoLocation unset;
    CHECK(locationNeedsSave(unset, la));
    CHECK(!locationNeedsSave(la, la));
    CHECK(!locationNeedsSave(la, geo(34.15f, -118.24f, -8)));   // ~7 mi
    CHECK(locationNeedsSave(la, geo(34.45f, -118.24f, -8)));    // ~28 mi
    CHECK(locationNeedsSave(geo(35.0f, -114.6f, -8), geo(35.0f, -114.59f, -7, false)));  // Colorado River
    CHECK(locationNeedsSave(geo(36.1f, -111.2f, -7, true), geo(36.1f, -111.2f, -7, false)));
  }
  {  // camera range options, imperial and metric labels, safe on a bad index
    CHECK(kCamRangeCount == 4);
    CHECK_NEAR(camRangeM(1), 0.25 * 1609.344, 1e-6);
    CHECK_NEAR(camRangeM(99), 0.25 * 1609.344, 1e-6);
    CHECK_STR(camRangeLabel(0, false), "0.1 mi");
    CHECK_STR(camRangeLabel(3, false), "1 mi");
    CHECK_STR(camRangeLabel(1, true), "400 m");
    CHECK_STR(camRangeLabel(3, true), "1.6 km");
    CHECK(nextCamRange(0) == 1);
    CHECK(nextCamRange(3) == 0);
    CHECK(nextCamRange(77) == 0);
  }
  {  // camera list: ask once a day when it was neither downloaded nor checked for 30 days
    const int64_t day = 86400, t = 1800000000;
    CHECK(!cameraAskDue(t, t - 29 * day, 0, 0));
    CHECK(cameraAskDue(t, t - 31 * day, 0, 0));
    CHECK(!cameraAskDue(t, t - 90 * day, t - 5 * day, 0));        // checked recently, nothing new
    CHECK(!cameraAskDue(t, t - 90 * day, 0, t - day / 2));        // already asked today
    CHECK(cameraAskDue(t, t - 90 * day, 0, t - day));
    CHECK(!cameraAskDue(t, 0, 0, 0));                             // no list on this unit: nothing to keep fresh
    CHECK(!cameraAskDue(1600000000, t, 0, 0));                    // clock behind the list: do not trust it
    // a download that lost most of the cameras is refused
    CHECK(cameraListPlausible(149000, 148868));
    CHECK(cameraListPlausible(125000, 148868));
    CHECK(!cameraListPlausible(100000, 148868));
    CHECK(!cameraListPlausible(900, 0) && cameraListPlausible(120000, 0));
    CHECK(parseHttpDate("Sat, 26 Dec 2026 21:05:09 GMT") == 1798319109);
    CHECK(parseHttpDate("nonsense") == 0 && parseHttpDate("") == 0 && parseHttpDate("Sat, 26 Foo 2026 21:05:09 GMT") == 0);
  }
  TEST_MAIN_END();
}
