// motion.h — where the truck is BETWEEN GPS reports, so the map can move smoothly.
// Pure C++; host-tested in test/gps/test_motion.cpp.
//
// The receiver reports once a second. In between, position carries on at the last
// speed and course; heading and map scale glide to their new values instead of
// jumping. Only for drawing: alarms, clock and stored location use real fixes.
#pragma once
#include <stdint.h>

class Motion {
 public:
  static constexpr uint32_t kGlideMs = 700;    // heading and scale changes are spread over this
  static constexpr uint32_t kAheadMs = 1500;   // never guess further than this without a report
  static constexpr double kMinMph = 3.0;       // below this, course is noise: stand still

  struct Pose { double lat = 0, lon = 0, headingDeg = 0, mPerPx = 1; };

  // A new report. courseDeg: direction of travel; headingDeg: which way is up on the map.
  void report(double lat, double lon, double mph, double courseDeg, double headingDeg, double mPerPx, uint32_t nowMs);
  Pose at(uint32_t nowMs) const;
  // Would a new picture differ from the last one? False when parked and settled.
  bool moving(uint32_t nowMs) const;
  void reset() { have_ = false; }              // next report() jumps straight there

 private:
  bool have_ = false;
  double lat_ = 0, lon_ = 0, mph_ = 0, course_ = 0;
  double head0_ = 0, turn_ = 0, scale0_ = 1, scale1_ = 1;
  uint32_t t0_ = 0;
};
