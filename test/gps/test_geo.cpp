// Host tests for src/gps/geo.* — distance, bearing and angle helpers.
#include "check.h"
#include "geo.h"

int main() {
  // Same point -> zero distance.
  CHECK_NEAR(geo::distanceM(40.0, -74.0, 40.0, -74.0), 0.0, 1e-6);
  // 0.25 mile due north (1 deg latitude ~ 111195 m on a 6371008.8 m sphere).
  CHECK_NEAR(geo::distanceM(40.0, -74.0, 40.0 + 0.25 * 1609.344 / 111195.0, -74.0), 402.3, 1.0);

  // Cardinal bearings from (40, -74).
  CHECK_NEAR(geo::bearingDeg(40.0, -74.0, 40.01, -74.0), 0.0, 0.5);
  CHECK_NEAR(geo::bearingDeg(40.0, -74.0, 40.0, -73.99), 90.0, 0.5);
  CHECK_NEAR(geo::bearingDeg(40.0, -74.0, 39.99, -74.0), 180.0, 0.5);
  CHECK_NEAR(geo::bearingDeg(40.0, -74.0, 40.0, -74.01), 270.0, 0.5);

  CHECK_NEAR(geo::wrap360(-10.0), 350.0, 1e-9);
  CHECK_NEAR(geo::wrap360(370.0), 10.0, 1e-9);
  CHECK_NEAR(geo::angleDiff(355.0, 5.0), 10.0, 1e-9);
  CHECK_NEAR(geo::angleDiff(90.0, 270.0), 180.0, 1e-9);
  CHECK_NEAR(geo::kMetersPerMile, 1609.344, 1e-9);
  TEST_MAIN_END();
}
