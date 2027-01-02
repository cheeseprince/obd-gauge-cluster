// Host test for src/alarm_scale.h.
#include <cstdio>
#include "alarm_scale.h"
static int failures = 0;
static void check(bool c, const char* m){ if(!c){ printf("FAIL: %s\n", m); failures++; } }
static bool near(float a, float b) { return std::fabs(a - b) < 0.002f; }

int main() {
  const float U = NAN;
  const Thresholds cool{220, 235, U, U}, volts{15.8f, 16.2f, 11.0f, 10.2f};
  AlarmScale s = alarmScale(220, cool);
  check(s.valid && !s.low && s.n == 2 && near(s.fill, 1 / 3.0f), "at the warning limit: one third");
  check(s.limit[0].value == 220 && !s.limit[0].critical && s.limit[1].value == 235 && s.limit[1].critical, "high: warning, critical");
  check(near(alarmScale(235, cool).fill, 2 / 3.0f), "at the critical limit: two thirds");
  check(alarmScale(400, cool).fill == 1, "far beyond stays on the bar");
  check(!alarmScale(200, cool).valid, "a normal value has no bar");
  s = alarmScale(10.2f, volts);
  check(s.valid && s.low && near(s.fill, 1 / 3.0f), "low critical limit: one third from the left");
  check(s.limit[0].critical && s.limit[0].value == 10.2f && !s.limit[1].critical, "low: critical, warning");
  check(alarmScale(2, volts).fill == 0, "far below stays on the bar");
  check(!alarmScale(16, volts).low && alarmScale(16, volts).limit[0].value == 15.8f, "same readout, high side");
  s = alarmScale(105, Thresholds{U, 100, U, U});
  check(s.n == 1 && s.limit[0].critical && near(s.fill, 0.75f), "one limit only");
  check(alarmScale(5, Thresholds{5, 5, U, U}).n == 1, "equal limits do not divide by zero");
  check(near(alarmScale(0, Thresholds{U, U, 0, U}).fill, 0.5f), "a limit of zero");
  check(!alarmScale(5, Thresholds{}).valid, "no limits");
  printf(failures ? "\n%d FAILED\n" : "\nALL PASS\n", failures);
  return failures ? 1 : 0;
}
