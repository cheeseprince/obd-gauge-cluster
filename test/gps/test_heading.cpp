// Host tests for src/gps/heading.* — NORTH UP until moving, then truck-up with hold.
#include "check.h"
#include "heading.h"

static GpsFix moving(double mph, double course, bool courseValid = true) {
  GpsFix f;
  f.valid = true;
  f.lat = 40.0;
  f.lon = -74.0;
  f.speedMph = mph;
  f.courseDeg = course;
  f.courseValid = courseValid;
  return f;
}

int main() {
  {  // starts_north_up
    HeadingTracker h;
    CHECK(h.mode() == HeadingMode::NorthUp);
    CHECK_NEAR(h.headingDeg(), 0.0, 1e-9);
  }
  {  // stays_north_up_when_slow_first
    HeadingTracker h;
    h.update(moving(2.0, 45.0));
    CHECK(h.mode() == HeadingMode::NorthUp);
    CHECK_NEAR(h.headingDeg(), 0.0, 1e-9);
  }
  {  // switches_at_speed (after 3 fast fixes in a row), then holds_when_slow
    HeadingTracker h;
    for (int i = 0; i < 3; ++i) h.update(moving(3.5, 90.0));
    CHECK(h.mode() == HeadingMode::TruckUp);
    CHECK_NEAR(h.headingDeg(), 90.0, 1e-9);
    h.update(moving(1.0, 200.0));
    CHECK(h.mode() == HeadingMode::TruckUp);
    CHECK_NEAR(h.headingDeg(), 90.0, 1e-9);
    for (int i = 0; i < 3; ++i) h.update(moving(30.0, 135.0));  // moving again: follows the course
    CHECK_NEAR(h.headingDeg(), 135.0, 1e-9);
  }
  {  // exactly 3 mph is not "above 3 mph"
    HeadingTracker h;
    h.update(moving(3.0, 90.0));
    CHECK(h.mode() == HeadingMode::NorthUp);
  }
  {  // fast but no course field, or no fix: ignored
    HeadingTracker h;
    h.update(moving(40.0, 0.0, false));
    CHECK(h.mode() == HeadingMode::NorthUp);
    GpsFix lost = moving(40.0, 90.0);
    lost.valid = false;
    h.update(lost);
    CHECK(h.mode() == HeadingMode::NorthUp);
  }
  {  // indoor jitter: one or two fast fixes between slow ones never switch to truck-up
     // (seen on a desk: truck-up at "2 mph, heading 267" while sitting still)
    HeadingTracker h;
    h.update(moving(4.0, 267.0));
    h.update(moving(4.2, 120.0));
    h.update(moving(1.0, 30.0));
    h.update(moving(5.0, 300.0));
    CHECK(h.mode() == HeadingMode::NorthUp);
    CHECK_NEAR(h.headingDeg(), 0.0, 1e-9);
  }
  {  // once in truck-up, a single jittery fast fix while parked doesn't move the heading
    HeadingTracker h;
    for (int i = 0; i < 3; ++i) h.update(moving(25.0, 90.0));
    h.update(moving(1.0, 0.0));
    h.update(moving(4.0, 200.0));  // one blip
    h.update(moving(1.0, 0.0));
    CHECK_NEAR(h.headingDeg(), 90.0, 1e-9);
  }
  TEST_MAIN_END();
}
