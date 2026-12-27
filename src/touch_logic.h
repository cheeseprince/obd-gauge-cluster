#pragma once
#include <cstdint>

// touch_logic.h — turn finger positions into gestures, for a gauge with no knob.
// Pure C++, no hardware; host-tested in test/test_touch_logic.cpp.
//
// Every gesture is reported where the finger went DOWN: that is what was aimed at.

struct TouchSample { bool down; int16_t x, y; };

enum class Gesture : uint8_t { None, Tap, SwipeLeft, SwipeRight, SwipeUp, SwipeDown, Hold, Repeat };

struct TouchEvent { Gesture g = Gesture::None; int16_t x = 0, y = 0; };

// Follows ONE finger through the chip's reports. The chip renumbers its points when a
// finger is lifted, so with two fingers "point 1" can jump across the screen, which
// looks like a swipe.
class TouchFinger {
 public:
  static const uint32_t SILENT_MS = 150;     // a finger on the glass reports every ~16 ms
  // A report: how many fingers, and the first one's track number and place. False = drop
  // the touch in progress; it stays dropped until every finger has been lifted.
  bool report(int fingers, uint8_t id, int16_t x, int16_t y, uint32_t nowMs, TouchSample& out);
  // No new report. False once a finger that was down has gone quiet.
  bool quiet(uint32_t nowMs, TouchSample& out);
 private:
  bool down_ = false, dropped_ = false;
  uint8_t id_ = 0;
  int16_t x_ = 0, y_ = 0;
  uint32_t lastMs_ = 0;
};

// Which touches count, given what is on the screen. `screen` is any number that changes
// when what can be pressed changes (touch_nav.h touchScreen()).
class TouchGuard {
 public:
  static const uint32_t SETTLE_MS = 400;     // a new screen must be seen before it can be pressed
  // True = ignore this finger: the screen changed under it, or had only just changed.
  bool drop(bool down, uint32_t screen, uint32_t nowMs);
 private:
  bool down_ = false, bad_ = false, first_ = true;
  uint32_t screen_ = 0, changedMs_ = 0;
};

class TouchLogic {
 public:
  static const int      TAP_PX    = 12;    // may wander less than this
  static const int      SWIPE_PX  = 60;    // must travel at least this
  static const uint32_t HOLD_MS   = 600;   // same as the knob's long press
  static const uint32_t REPEAT_MS = 150;   // while still held: − and + buttons

  // One reading of the panel. Tap and swipes come when the finger is lifted, Hold
  // and Repeat while it is down.
  TouchEvent update(const TouchSample& s, uint32_t nowMs);

  // Ignore the finger that is down now until it is lifted.
  void cancel() { if (down_) ignore_ = true; }

 private:
  bool down_ = false;
  bool ignore_ = true;    // until the panel has been seen untouched once
  bool moved_ = false, held_ = false;
  int16_t x0_ = 0, y0_ = 0, x_ = 0, y_ = 0;
  uint32_t t0_ = 0;       // when the finger went down; after a hold, the last repeat
};
