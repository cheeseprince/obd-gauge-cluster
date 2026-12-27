// motion.cpp — see motion.h.
#include "motion.h"

#include <algorithm>
#include <cmath>

namespace {
constexpr double kRad = 3.14159265358979 / 180;
double wrap360(double d) { d = std::fmod(d, 360); return d < 0 ? d + 360 : d; }
}  // namespace

void Motion::report(double lat, double lon, double mph, double courseDeg, double headingDeg, double mPerPx,
                    uint32_t nowMs) {
  const Pose p = have_ ? at(nowMs) : Pose{lat, lon, headingDeg, mPerPx};  // carry on from what is on screen
  head0_ = p.headingDeg;
  turn_ = wrap360(headingDeg - p.headingDeg + 180) - 180;                 // the short way round
  scale0_ = p.mPerPx;
  scale1_ = mPerPx;
  lat_ = lat; lon_ = lon;
  mph_ = mph >= kMinMph ? mph : 0;
  course_ = courseDeg;
  t0_ = nowMs;
  have_ = true;
}

Motion::Pose Motion::at(uint32_t nowMs) const {
  Pose p;
  const uint32_t dt = nowMs - t0_;
  const double m = mph_ * 0.44704 * std::min(dt, kAheadMs) / 1000.0;
  p.lat = lat_ + m * std::cos(course_ * kRad) / 111195.0;
  p.lon = lon_ + m * std::sin(course_ * kRad) / (111195.0 * std::cos(lat_ * kRad));
  const double g = std::min(1.0, dt / static_cast<double>(kGlideMs));
  p.headingDeg = wrap360(head0_ + turn_ * g);
  p.mPerPx = scale0_ * std::pow(scale1_ / scale0_, g);
  return p;
}

bool Motion::moving(uint32_t nowMs) const {
  if (!have_) return false;
  const uint32_t dt = nowMs - t0_;
  if (mph_ > 0 && dt < kAheadMs) return true;
  return dt < kGlideMs && (std::fabs(turn_) > 0.5 || std::fabs(std::log(scale1_ / scale0_)) > 0.01);
}
