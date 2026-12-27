// touch_logic.cpp — see touch_logic.h.
#include "touch_logic.h"

#include <cstdlib>

TouchEvent TouchLogic::update(const TouchSample& s, uint32_t now) {
  if (!s.down) {
    const bool lifted = down_ && !ignore_;
    down_ = ignore_ = false;
    if (!lifted || held_) return {};
    const int dx = x_ - x0_, dy = y_ - y0_, ax = abs(dx), ay = abs(dy);
    if (!moved_) return {Gesture::Tap, x0_, y0_};
    // Clearly one direction: the longer side at least 1.5 times the other.
    if (ax >= SWIPE_PX && 2 * ax >= 3 * ay) return {dx < 0 ? Gesture::SwipeLeft : Gesture::SwipeRight, x0_, y0_};
    if (ay >= SWIPE_PX && 2 * ay >= 3 * ax) return {dy < 0 ? Gesture::SwipeUp : Gesture::SwipeDown, x0_, y0_};
    return {};
  }
  if (ignore_) { down_ = true; return {}; }
  if (!down_) {                              // finger just went down
    down_ = true;
    moved_ = held_ = false;
    x0_ = x_ = s.x;
    y0_ = y_ = s.y;
    t0_ = now;
    return {};
  }
  x_ = s.x;
  y_ = s.y;
  if (abs(x_ - x0_) >= TAP_PX || abs(y_ - y0_) >= TAP_PX) moved_ = true;
  if (held_) {
    if (moved_ || now - t0_ < REPEAT_MS) return {};
    t0_ = now;
    return {Gesture::Repeat, x0_, y0_};
  }
  if (!moved_ && now - t0_ >= HOLD_MS) {     // unsigned difference: safe across the clock wrap
    held_ = true;
    t0_ = now;
    return {Gesture::Hold, x0_, y0_};
  }
  return {};
}
