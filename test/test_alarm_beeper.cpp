// Host test for src/alarm_beeper.h: pulse counts, repeat, pitches, and every way it must go silent.
#include <cstdio>
#include <initializer_list>
#include "alarm_beeper.h"
static int failures = 0;
static void check(bool c, const char* m){ if(!c){ printf("FAIL: %s\n", m); failures++; } }

struct Run {
  AlarmBeeper b;
  uint32_t now;
  uint16_t hz = 0;
  explicit Run(uint32_t start = 1000) : now(start) {}
  // Runs `ms` in 10 ms passes and returns how many times it went from silent to sounding.
  int go(uint32_t ms, BeepLevel l, AlarmSound s = AlarmSound::LowBeep) {
    int n = 0;
    for (uint32_t t = 0; t < ms; t += 10, now += 10) {
      uint16_t v = b.update(now, l, s);
      n += v && !hz;
      hz = v;
    }
    return n;
  }
};

int main() {
  const BeepLevel N = BeepLevel::None, W = BeepLevel::Warning, C = BeepLevel::Critical;
  const AlarmSound Off = AlarmSound::Off;
  { Run r; check(r.go(20000, N) == 0, "no alarm: silent"); }
  { Run r; check(r.go(60000, W) == 2, "warning: two beeps, then quiet");
    r.go(100, N); check(r.go(1000, W) == 2, "a fresh warning beeps again"); }
  { Run r; check(r.go(1000, C) == 3, "critical: three beeps");
    check(r.go(1990, C) == 0, "quiet until the period is up");
    check(r.go(6000, C) == 6, "then three every 3 s"); }
  { Run r; int n = 0;                                  // hovering on the critical limit for 9 s
    for (int i = 0; i < 9; i++) { n += r.go(500, C); n += r.go(500, W); }
    check(n == 9, "hovering does not repeat faster than the period"); }
  { Run r; r.go(10000, W); check(r.go(1000, C) == 3, "warning -> critical sounds at once"); }
  { Run r; r.go(1000, C); check(r.go(20000, W) == 0, "critical -> warning: quiet"); }
  { Run r(0xFFFFFFFFu - 2000); check(r.go(6000, C) == 6, "millis() wrap"); }

  for (int i = 1; i < (int)AlarmSound::COUNT; i++) {   // every sound
    const AlarmSound s = (AlarmSound)i;
    for (bool crit : {false, true}) {
      check(alarmTone(s, crit, 0) != 0, "starts at once");
      bool ok = true;
      for (uint32_t t = 0; t < 10000; t++) {
        const uint16_t f = alarmTone(s, crit, t);
        if (f && (f < 2000 || f > 4500 || t >= AlarmBeeper::PATTERN_MAX)) ok = false;
      }
      check(ok, "pitch in range, and over by PATTERN_MAX");
      Run r; r.go(30, crit ? C : W, s); check(r.hz, "sounding");
      r.go(10, N, s); check(!r.hz && r.go(20000, N, s) == 0, "dismissed in the middle: off at once, and stays off");
      Run q; q.go(30, crit ? C : W, s); q.go(10, crit ? C : W, Off); check(!q.hz, "switched off in the middle");
    }
    check(alarmSoundName(s)[0], "has a name");
  }
  { Run r; check(r.go(20000, C, Off) == 0, "OFF: silent"); }
  { Run r; r.b.preview(r.now); check(r.go(10000, N) == 5, "preview: two beeps, then three");
    Run q; q.b.preview(q.now); check(q.go(10000, N, Off) == 0, "no preview of OFF");
    Run p; p.b.preview(p.now); p.go(200, N);   // 200 ms: in the gap, so that beeps are counted whole
    check(p.go(1000, C) == 3 && p.go(10000, N) == 0, "a real alarm ends a preview"); }
  { AlarmSound s = Off; int n = 0; do { s = nextAlarmSound(s); n++; } while (s != Off);
    check(n == (int)AlarmSound::COUNT, "the setting cycles through all of them"); }
  printf(failures ? "\n%d FAILED\n" : "\nALL PASS\n", failures);
  return failures ? 1 : 0;
}
