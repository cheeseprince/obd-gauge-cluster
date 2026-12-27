// heading.h — which way is "up" on the screen.
// Pure C++; host-tested in test/gps/test_heading.cpp.
//
// GPS only knows direction while moving, so the screen starts NORTH UP and
// switches to truck-up (top = front of truck) the first time speed goes above
// 3 mph with a course for kStreak fixes in a row. Below that the last good
// course is held, so arrows don't spin at a red light, and indoor/parked GPS
// jitter (single fast-looking fixes) never sets the heading.
#pragma once
#include "nmea.h"

enum class HeadingMode { NorthUp, TruckUp };

class HeadingTracker {
 public:
  static constexpr double kMinSpeedMph = 3.0;  // course is noise below this
  static constexpr int kStreak = 3;            // consecutive fast fixes (1 Hz: 3 s) to trust it
  void update(const GpsFix& f);
  HeadingMode mode() const { return mode_; }
  double headingDeg() const { return heading_; }  // 0 in NorthUp

 private:
  HeadingMode mode_ = HeadingMode::NorthUp;
  double heading_ = 0.0;
  int fast_ = 0;  // consecutive fixes above kMinSpeedMph with a course
};
