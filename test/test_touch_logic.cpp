// Host tests for src/touch_logic.* — finger positions into taps, swipes and holds.
#include <cstdio>
#include "touch_logic.h"
static int failures = 0;
static void check(bool c, const char* m) { if (!c) { printf("FAIL: %s\n", m); failures++; } }

// A panel that has already seen an untouched moment, as after start-up.
struct Finger {
  TouchLogic t;
  uint32_t now;
  int taps = 0, holds = 0, repeats = 0, others = 0;
  TouchEvent last;
  explicit Finger(uint32_t start = 1000) : now(start) { step(false, 0, 0); }
  void step(bool down, int x, int y, uint32_t ms = 15) {
    now += ms;
    const TouchEvent e = t.update({down, (int16_t)x, (int16_t)y}, now);
    if (e.g == Gesture::None) return;
    last = e;
    if (e.g == Gesture::Tap) taps++;
    else if (e.g == Gesture::Hold) holds++;
    else if (e.g == Gesture::Repeat) repeats++;
    else others++;
  }
  // Slide from (x0,y0) to (x1,y1) in 100 ms, then lift.
  Gesture slide(int x0, int y0, int x1, int y1) {
    last = TouchEvent{};
    for (int i = 0; i <= 5; i++) step(true, x0 + (x1 - x0) * i / 5, y0 + (y1 - y0) * i / 5, 20);
    step(false, 0, 0);
    return last.g;
  }
};

int main() {
  {  // tap: reported once, at the place the finger went down
    Finger f;
    for (int i = 0; i < 7; i++) f.step(true, 100, 100);
    check(f.taps == 0, "nothing while the finger is down");
    f.step(false, 0, 0);
    f.step(false, 0, 0);
    check(f.taps == 1 && f.last.x == 100 && f.last.y == 100, "one tap, where the finger went down");
  }
  {  // how far a tap may wander
    Finger f;
    check(f.slide(100, 100, 111, 100) == Gesture::Tap, "11 px is still a tap");
    check(f.last.x == 100, "reported where it started");
    check(f.slide(100, 100, 130, 100) == Gesture::None, "30 px is neither a tap nor a swipe");
    check(f.slide(100, 100, 130, 100) == Gesture::None && f.taps == 1, "and leaves nothing behind");
  }
  {  // out and back again is not a tap
    Finger f;
    f.step(true, 100, 100); f.step(true, 140, 100); f.step(true, 100, 100); f.step(false, 0, 0);
    check(f.taps == 0, "a finger that wandered off and came back is not a tap");
  }
  {  // swipes, and no guessing on a diagonal
    Finger f;
    check(f.slide(300, 100, 230, 110) == Gesture::SwipeLeft, "swipe left");
    check(f.slide(230, 100, 300, 110) == Gesture::SwipeRight, "swipe right");
    check(f.slide(200, 250, 205, 180) == Gesture::SwipeUp, "swipe up");
    check(f.slide(200, 100, 205, 170) == Gesture::SwipeDown, "swipe down");
    check(f.slide(100, 100, 160, 155) == Gesture::None, "a diagonal is not a swipe");
    check(f.slide(100, 100, 159, 100) == Gesture::None, "59 px is too short");
    check(f.slide(100, 100, 160, 100) == Gesture::SwipeRight, "60 px is enough");
  }
  {  // hold, then repeat; lifting afterwards does nothing
    Finger f;
    f.step(true, 50, 60);
    for (int i = 0; i < 39; i++) f.step(true, 50, 60);          // 585 ms
    check(f.holds == 0, "not yet a hold at 585 ms");
    f.step(true, 50, 60);                                       // 600 ms
    check(f.holds == 1 && f.last.x == 50 && f.last.y == 60, "hold at 600 ms");
    for (int i = 0; i < 40; i++) f.step(true, 50, 60);          // 600 ms more
    check(f.holds == 1 && f.repeats == 4, "then one repeat every 150 ms");
    f.step(false, 0, 0);
    check(f.taps == 0 && f.others == 0, "lifting after a hold does nothing");
  }
  {  // sliding is never a hold, however long it takes
    Finger f;
    for (int i = 0; i < 100; i++) f.step(true, 100 + i, 100);
    check(f.holds == 0 && f.repeats == 0, "a slow slide is not a hold");
  }
  {  // a finger already on the glass at start-up
    TouchLogic t;
    int n = 0;
    uint32_t now = 100;
    for (int i = 0; i < 200; i++) n += t.update({true, 10, 10}, now += 15).g != Gesture::None;
    n += t.update({false, 0, 0}, now += 15).g != Gesture::None;
    check(n == 0, "a finger resting there at start-up does nothing");
    t.update({true, 10, 10}, now += 15);
    check(t.update({false, 0, 0}, now += 15).g == Gesture::Tap, "the next touch works");
  }
  {  // cancel(): ignore this finger until it has been lifted
    Finger f;
    f.step(true, 100, 100);
    f.t.cancel();
    for (int i = 0; i < 100; i++) f.step(true, 100, 100);
    f.step(false, 0, 0);
    check(f.taps == 0 && f.holds == 0, "a cancelled touch does nothing");
    check(f.slide(100, 100, 100, 100) == Gesture::Tap, "the next touch works");
    f.t.cancel();                                                // no finger down
    check(f.slide(100, 100, 100, 100) == Gesture::Tap, "cancel with no finger down costs nothing");
  }
  {  // the millisecond clock wraps in the middle of a hold
    Finger f(0xFFFFFFFFu - 300);
    for (int i = 0; i < 45; i++) f.step(true, 50, 60);
    check(f.holds == 1, "one hold across the clock wrap");
  }
  // --- TouchFinger: from chip reports to one finger. Counts gestures made on the way.
  {
    struct Chip {
      TouchFinger f; TouchLogic t; uint32_t now = 1000; int gestures = 0; Gesture last = Gesture::None;
      void feed(bool ok, const TouchSample& p) {
        if (!ok) { t.cancel(); return; }
        const TouchEvent e = t.update(p, now);
        if (e.g != Gesture::None) { gestures++; last = e.g; }
      }
      void rep(int n, int id = 0, int x = 0, int y = 0) { now += 16; TouchSample p{false, 0, 0}; feed(f.report(n, (uint8_t)id, (int16_t)x, (int16_t)y, now, p), p); }
      void quiet(int ms) { for (int i = 0; i < ms; i += 16) { now += 16; TouchSample p{false, 0, 0}; feed(f.quiet(now, p), p); } }
      Chip() { rep(0); }
    };
    Chip a;
    for (int i = 0; i < 5; i++) a.rep(1, 3, 100, 100);
    a.rep(0);
    check(a.gestures == 1 && a.last == Gesture::Tap, "one finger: a tap");
    for (int i = 0; i < 6; i++) a.rep(1, 4, 300 - i * 30, 100);
    a.rep(0);
    check(a.gestures == 2 && a.last == Gesture::SwipeLeft, "one finger: a swipe");

    Chip b;                                   // A down, B lands, A lifts: B becomes point 1
    b.rep(1, 0, 100, 150); b.rep(1, 0, 100, 150);
    b.rep(2, 0, 100, 150); b.rep(2, 0, 100, 150);
    b.rep(1, 1, 400, 150); b.rep(1, 1, 400, 150);
    b.rep(0);
    check(b.gestures == 0, "two fingers are never a swipe");
    b.rep(1, 2, 50, 50); b.rep(0);
    check(b.gestures == 1, "the next touch works");

    Chip c;                                   // the same, but the report with two was missed
    c.rep(1, 0, 100, 150); c.rep(1, 1, 400, 150); c.rep(0);
    check(c.gestures == 0, "another finger took over: not a swipe");

    Chip d;                                   // the chip goes quiet under a resting finger
    d.rep(1, 0, 100, 100); d.quiet(200); d.rep(1, 0, 100, 100); d.rep(1, 0, 100, 100); d.rep(0);
    check(d.gestures == 0, "quiet, then the same finger: not a tap");
    d.rep(1, 1, 100, 100); d.rep(0);
    check(d.gestures == 1, "the next touch works");
    Chip e;
    e.rep(1, 0, 100, 100); e.quiet(60); e.rep(0);
    check(e.gestures == 1, "a short pause is still the same tap");
  }

  // --- TouchGuard: the screen changes under a finger, or just before it lands.
  {
    TouchGuard g;
    uint32_t t = 5000;
    check(!g.drop(false, 1, t) && !g.drop(true, 1, t += 500) && !g.drop(false, 1, t += 100), "same screen: fine");
    check(!g.drop(true, 1, t += 500), "finger down");
    check(g.drop(true, 2, t += 15) && g.drop(false, 2, t += 15), "the screen changed under it: dropped until lifted");
    check(g.drop(true, 2, t += 100) && g.drop(false, 2, t += 100), "too soon after the change: also dropped");
    check(!g.drop(true, 2, t += 400) && !g.drop(false, 2, t += 50), "later: fine");
    check(!g.drop(true, 2, t += 60) && !g.drop(false, 2, t += 50), "quick taps on the same screen are fine");
    TouchGuard w;
    t = 0xFFFFFFFFu - 100;
    w.drop(false, 1, t); w.drop(false, 2, t += 50);
    check(w.drop(true, 2, t += 200) && !(w.drop(false, 2, t += 10), w.drop(true, 2, t += 300)), "across the clock wrap");
  }

  printf(failures ? "\n%d FAILED\n" : "\nALL PASS\n", failures);
  return failures ? 1 : 0;
}
