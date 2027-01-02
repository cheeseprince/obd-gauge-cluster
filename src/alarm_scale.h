#pragma once
#include <cmath>
#include "gauge_model.h"   // Thresholds

// alarm_scale.h - the bar on the alarm screen: how far the value is into its limits.
// Pure maths (test/test_alarm_scale.cpp).
//
// With both limits the bar is in thirds, so it always reads the same way:
//   high alarm:  ok | warning | critical        low alarm:  critical | warning | ok
// and one third is the distance between the two limits. With one limit it is in halves and
// spans a tenth of the limit either side. It never leaves 0..1; beyond an end it stays there.
struct AlarmScale {
  bool  valid = false;             // false: the value is not past any limit, so draw no bar
  bool  low   = false;             // tripped a low limit
  float fill  = 0;                 // the value's place on the bar, 0..1
  int   n     = 0;                 // how many limits: 1 or 2
  struct Limit { float at, value; bool critical; } limit[2] = {};   // left to right
};

inline AlarmScale alarmScale(float v, const Thresholds& t) {
  AlarmScale s;
  const bool hi = v >= t.warnHi || v >= t.critHi;   // comparisons with an unset (NAN) limit are false
  const bool lo = v <= t.warnLo || v <= t.critLo;
  if (!hi && !lo) return s;
  s.valid = true;
  s.low = !hi;
  const float warn = hi ? t.warnHi : t.warnLo, crit = hi ? t.critHi : t.critLo;
  float left, right;
  if (!std::isnan(warn) && !std::isnan(crit) && warn != crit) {
    const float a = hi ? warn : crit, b = hi ? crit : warn, third = b - a;
    left = a - third; right = b + third;
    s.n = 2;
    s.limit[0] = {1 / 3.0f, a, !hi};
    s.limit[1] = {2 / 3.0f, b, hi};
  } else {
    const bool c = std::isnan(warn);
    const float a = c ? crit : warn, half = a != 0 ? std::fabs(a) * 0.1f : 1.0f;
    left = a - half; right = a + half;
    s.n = 1;
    s.limit[0] = {0.5f, a, !std::isnan(crit)};
  }
  s.fill = (v - left) / (right - left);
  if (!(s.fill > 0)) s.fill = 0;
  if (s.fill > 1) s.fill = 1;
  return s;
}
