// heading.cpp — see heading.h.
#include "heading.h"

void HeadingTracker::update(const GpsFix& f) {
  // Only a valid, moving fix with a course says anything about direction, and
  // only after kStreak of them in a row (GPS jitter while parked can look fast).
  if (!f.valid || !f.courseValid || f.speedMph <= kMinSpeedMph) {
    fast_ = 0;
    return;
  }
  if (++fast_ < kStreak) return;
  mode_ = HeadingMode::TruckUp;
  heading_ = f.courseDeg;
}
