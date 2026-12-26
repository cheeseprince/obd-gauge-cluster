// Host tests for the GPS changes to existing code: places that do not observe DST.
#include "check.h"
#include "ntp_time.h"
#include "solar.h"

int main() {
  GeoLocation az;                                   // Phoenix
  az.lat = 33.45f; az.lon = -112.07f; az.tzStd = -7;
  const time_t july = 1783000000;                   // 2026-07-02 13:46:40 UTC
  CHECK(utcToLocal(july, az).h == 7);               // default: US DST, as before this change
  az.dst = false;
  CHECK(utcToLocal(july, az).h == 6);
  float rise = 0, set = 0, riseDst = 0, setDst = 0;
  CHECK(sunTimesLocal(2026, 7, 2, az, rise, set));
  az.dst = true;
  CHECK(sunTimesLocal(2026, 7, 2, az, riseDst, setDst));
  CHECK_NEAR(riseDst - rise, 1.0, 1e-3);
  CHECK_NEAR(setDst - set, 1.0, 1e-3);
  CHECK(sunTimesLocal(2026, 1, 2, az, riseDst, setDst));   // winter: the flag changes nothing
  az.dst = false;
  CHECK(sunTimesLocal(2026, 1, 2, az, rise, set));
  CHECK_NEAR(rise, riseDst, 1e-6);
  TEST_MAIN_END();
}
