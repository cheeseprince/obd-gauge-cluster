// Host tests for src/gps/motion.* — position, heading and scale between GPS reports.
#include "check.h"
#include "geo.h"
#include "motion.h"

int main() {
  const double kLat = 40.33, kLon = -74.03;
  {  // 60 mph east: half a second later it is 13.4 m further east
    Motion m;
    m.report(kLat, kLon, 60, 90, 90, 2.0, 10000);
    Motion::Pose p = m.at(10000);
    CHECK_NEAR(p.lat, kLat, 1e-9); CHECK_NEAR(p.lon, kLon, 1e-9);
    CHECK_NEAR(p.headingDeg, 90, 1e-9); CHECK_NEAR(p.mPerPx, 2.0, 1e-9);
    p = m.at(10500);
    CHECK_NEAR(geo::distanceM(kLat, kLon, p.lat, p.lon), 13.41, 0.05);
    CHECK_NEAR(geo::bearingDeg(kLat, kLon, p.lat, p.lon), 90, 0.5);
    CHECK(m.moving(10500));
    // reports stop (tunnel): it stops guessing after 1.5 s
    CHECK_NEAR(geo::distanceM(kLat, kLon, m.at(20000).lat, m.at(20000).lon), 40.2, 0.1);
    CHECK(!m.moving(20000));
  }
  {  // parked: jitter in course does not move it, and nothing needs redrawing
    Motion m;
    m.report(kLat, kLon, 0.8, 200, 45, 1.0, 5000);
    CHECK_NEAR(geo::distanceM(kLat, kLon, m.at(5900).lat, m.at(5900).lon), 0, 1e-6);
    CHECK(!m.moving(5900));
  }
  {  // heading turns the short way, gradually, and arrives
    Motion m;
    m.report(kLat, kLon, 20, 350, 350, 1.0, 1000);
    m.report(kLat, kLon, 20, 20, 20, 1.0, 2000);
    CHECK_NEAR(m.at(2000).headingDeg, 350, 1e-6);
    CHECK_NEAR(m.at(2350).headingDeg, 5, 1e-6);
    CHECK_NEAR(m.at(2700).headingDeg, 20, 1e-6);
    m.report(kLat, kLon, 20, 80, 80, 1.0, 2350);          // a new report mid-turn carries on from there
    CHECK_NEAR(m.at(2350).headingDeg, 5, 1e-6);
  }
  {  // scale glides by equal ratios; still "moving" until it settles, even when parked
    Motion m;
    m.report(kLat, kLon, 0, 0, 0, 4.0, 1000);
    m.report(kLat, kLon, 0, 0, 0, 1.0, 2000);
    CHECK_NEAR(m.at(2350).mPerPx, 2.0, 1e-6);
    CHECK(m.moving(2350));
    CHECK_NEAR(m.at(2800).mPerPx, 1.0, 1e-9);
    CHECK(!m.moving(2800));
    m.reset();
    CHECK(!m.moving(2800));
    m.report(kLat, kLon, 0, 0, 90, 3.0, 9000);
    CHECK_NEAR(m.at(9000).mPerPx, 3.0, 1e-9);             // after reset: no glide
    CHECK_NEAR(m.at(9000).headingDeg, 90, 1e-9);
  }
  {  // millis() wraps after 49 days
    Motion m;
    m.report(kLat, kLon, 60, 0, 0, 1.0, 0xFFFFFF00u);
    CHECK_NEAR(geo::distanceM(kLat, kLon, m.at(244).lat, m.at(244).lon), 13.41, 0.05);
  }
  TEST_MAIN_END();
}
