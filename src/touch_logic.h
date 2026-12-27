#pragma once
#include <cstdint>

// touch_logic.h — turn finger positions into gestures, for a gauge with no knob.
// Pure C++, no hardware; host-tested in test/test_touch_logic.cpp.
//
// Every gesture is reported where the finger went DOWN: that is what was aimed at.

struct TouchSample { bool down; int16_t x, y; };

enum class Gesture : uint8_t { None, Tap, SwipeLeft, SwipeRight, SwipeUp, SwipeDown, Hold, Repeat };

struct TouchEvent { Gesture g = Gesture::None; int16_t x = 0, y = 0; };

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
