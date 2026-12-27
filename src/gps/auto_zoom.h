// auto_zoom.h — map scale that follows the cameras.
// Pure C++; host-tested in test/gps/test_auto_zoom.cpp.
//
// The range setting only decides which cameras are shown. The scale fits the
// nearest one, plus every camera at a similar distance, inside kFitPx of the
// truck: close to a camera the intersection fills the screen, and it backs out
// as the camera falls behind. With no camera in range it shows the whole range.
#pragma once
#include <stddef.h>

#include "camera_db.h"

class AutoZoom {
 public:
  static constexpr double kFitPx = 125;        // inside the screen in every direction
  static constexpr double kMinMPerPx = 0.4;    // closest: about 190 x 130 m on screen
  static constexpr double kSimilar = 1.5;      // "about the same distance": this times the nearest...
  static constexpr double kSimilarM = 30;      // ...plus this (so close-in groups hold together)
  static constexpr double kInStep = 1.5;       // most it may change per update (about 1 s)
  static constexpr double kOutStep = 2.0;      // faster outwards: a camera must not stay off screen
  static constexpr double kDeadband = 1.06;    // ignore smaller changes, so the map holds still when parked

  // hits: cameras in range, nearest first. Call once per position update.
  double update(const CameraHit* hits, size_t n, double rangeM);
  double mPerPx() const { return cur_; }
  void reset() { cur_ = 0; }                   // next update() jumps straight to its target

  static double target(const CameraHit* hits, size_t n, double rangeM);

 private:
  double cur_ = 0;
};
